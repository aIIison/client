#include "match_lobby.h"

#include "bridge/coop_logic.h"
#include "callback.h"
#include "console.h"
#include "frontend_interface.h"
#include "game_modules.h"
#include "session_call.h"
#include "text.h"
#include "workshop_map.h"

#include <cstdio>
#include <cstring>
#include <string>

// the coop lobby's match session. match_lobby_steam.cpp has its Steam side.
namespace p2sr {
	namespace {
		// maps that aren't a course's. the game marks one as finished when a player leaves it, and its own progress
		// reset never clears that again (docs/re/coop.md, "What a reset leaves").
		constexpr const char* maps_outside_courses[]{ "mp_coop_lobby_2", "mp_coop_lobby_3", "mp_coop_credits",
		                                              "mp_coop_community_hub" };

		// the engine's and the server's words for leaving a map (docs/re/coop_lobby.md), without the names and the
		// numbers that some have around them. a longer text comes before one it contains.
		constexpr const char* known_reasons[]{
		    "#GameUI_Disconnect_TooManyCommands",
		    "Partner disconnected",
		    "Connection to server timed out",
		    "Steam connection lost",
		    "Connection lost",
		    "Connection closing",
		    "Server shutting down",
		    "Client dropped by server",
		    "Disconnect by server",
		    "timed out",
		    "overflowed reliable channel",
		    "Buffer overflow in net message",
		    "Kicked and banned",
		    "Kicked by",
		    "VAC banned",
		    "No Steam logon",
		    "Not logged on",
		    "differs from the server's",
		    "Missing map",
		    "Cannot continue without model",
		};

		// whether game/mode is a coop session's: coop, coop_challenge or coop_community.
		bool coop_mode_text( const char* mode ) noexcept {
			return mode && std::strncmp( mode, "coop", 4 ) == 0;
		}

		// whether a map's name can go into KeyValues text as one bare word. a workshop map's is a path.
		bool plain_map( const char* map, bool workshop ) noexcept {
			if( !map || !*map || std::strlen( map ) >= sizeof( lobby_state_t::m_map ) )
				return false;

			if( workshop_map( map ) != workshop )
				return false;

			// only letters, digits and '_', and in a path '/' and '-'.
			for( const char* at = map; *at; ++at ) {
				const char character = lowercase( *at );
				const bool letter    = character >= 'a' && character <= 'z';
				const bool digit     = character >= '0' && character <= '9';
				const bool path      = workshop && ( character == '/' || character == '-' );
				if( !letter && !digit && !path && character != '_' )
					return false;
			}

			return true;
		}

		const char* yes_no( bool value ) noexcept {
			return value ? "yes" : "no";
		}

		// the session's part for this game, from its system data.
		lobby_role_t session_role( const char* type ) noexcept {
			if( std::strcmp( type, "host" ) == 0 )
				return lobby_role_t::host;

			return std::strcmp( type, "client" ) == 0 ? lobby_role_t::guest : lobby_role_t::none;
		}

		// the game's KeyValues symbols, for sdk::key_symbols_t. a new one gives both of its forms.
		std::int32_t game_symbol( void* context, const char* name, bool create, std::int32_t& case_sensitive ) {
			auto* keys     = static_cast< sdk::IKeyValuesSystem* >( context );
			case_sensitive = sdk::INVALID_KEY_SYMBOL;

			if( !create )
				return keys->GetSymbolForString( name, false );

			std::int32_t case_insensitive = sdk::INVALID_KEY_SYMBOL;
			case_sensitive                = keys->GetSymbolForStringCaseSensitive( case_insensitive, name, true );

			return case_insensitive;
		}

		const char* game_symbol_name( void* context, std::int32_t case_sensitive ) {
			return static_cast< sdk::IKeyValuesSystem* >( context )->GetStringForSymbol( case_sensitive );
		}
	}

	MatchLobby::~MatchLobby( ) {
		remove( );
	}

	bool MatchLobby::install( const sources_t& sources ) {
		if( !sources.m_events )
			return false;

		remove( );

		m_sources = sources;
		m_frames  = 0;
		m_gave_up = false;

		// the frames first look for the game, then read the session after each event.
		return m_sources.m_events->add_listener< frame_event_t >( member_callback< &MatchLobby::on_frame >, this );
	}

	void MatchLobby::remove( ) {
		if( m_sources.m_events )
			m_sources.m_events->remove_listeners( this );

		// as the process exits, the game's modules may be gone before the client.
		if( m_subscription && sdk::matchmaking( ) )
			m_subscription->Unsubscribe( &m_sink );

		// no invite comes in any more, and the game may start by itself again.
		disconnect_steam( );
		hold_auto_start( false );

		// forget the game, Steam and the session.
		m_sources           = { };
		m_framework         = nullptr;
		m_subscription      = nullptr;
		m_key_values_system = nullptr;
		m_symbols           = { };
		m_friends           = nullptr;
		m_matchmaking       = nullptr;
		m_utils             = nullptr;
		m_state             = { };
		m_joining           = false;
		m_failed            = false;
		m_error[ 0 ]        = '\0';
		m_invite_count      = 0;
		m_dirty             = false;
		forget_partner( );
	}

	void MatchLobby::give_up( const char* why ) {
		m_gave_up = true;
		console_print( "[p2sr] coop_lobby: %s\n", why );

		if( m_sources.m_failed )
			m_sources.m_failed( m_sources.m_context, why );
	}

	bool MatchLobby::connect( ) {
		const Module matchmaking = sdk::matchmaking( );
		if( !matchmaking )
			return false;

		// the game's match framework.
		m_framework = frontend::find_interface< sdk::IMatchFramework >( matchmaking );
		if( !m_framework ) {
			give_up( "the game's match framework wasn't found; the stock coop lobby stays" );
			return false;
		}

		// its KeyValues, which every call to it takes.
		m_key_values_system = sdk::KeyValuesSystem( );
		if( !m_key_values_system ) {
			m_framework = nullptr;
			give_up( "the game's KeyValues system wasn't found; the stock coop lobby stays" );

			return false;
		}

		m_symbols = { &game_symbol, &game_symbol_name, m_key_values_system };

		// its events.
		sdk::IMatchEventsSubscription* subscription = m_framework->GetEventsSubscription( );
		if( !subscription ) {
			m_framework = nullptr;
			give_up( "the match framework's events weren't found; the stock coop lobby stays" );

			return false;
		}

		subscription->Subscribe( &m_sink );
		m_subscription = subscription;

		// Steam is optional: without it the lobby still hosts, starts, and joins through the game's own
		// invites.
		connect_steam( );
		m_dirty = true;

		return true;
	}

	void MatchLobby::on_frame( const frame_event_t& ) {
		if( !m_subscription ) {
			if( m_gave_up || m_frames++ % frontend::find_interval_frames != 0 )
				return;

			if( !connect( ) )
				return;
		}

		if( m_dirty )
			refresh( );
	}

	void MatchLobby::EventSink::OnEvent( sdk::KeyValues* event ) {
		if( event )
			m_lobby.on_event( event );
	}

	// the events that change what the lobby shows. the event is gone after this returns, so only flags are
	// kept, and the next frame reads the session again.
	void MatchLobby::on_event( const sdk::KeyValues* event ) {
		const char* name    = sdk::key_name( m_symbols, event );
		const auto  matches = [ name ]( const char* other ) { return std::strcmp( name, other ) == 0; };

		// the session changed, or something went wrong with it.
		if( matches( "OnMatchSessionUpdate" ) ) {
			const char* state = sdk::key_text( m_symbols, event, "state" );
			if( std::strcmp( state, "progress" ) == 0 )
				return;

			if( std::strcmp( state, "error" ) == 0 ) {
				m_failed = true;
				copy_text( m_error, m_joining ? "Couldn't join the session: it may be full or gone"
				                              : "The session reported an error" );
			}

			m_dirty = true;
			return;
		}

		if( on_workshop_event( name, event ) )
			return;

		// the guest's game is ready for the map.
		if( matches( "Command::Portal2::ClientReadyToStart" ) ) {
			m_partner_ready   = true;
			m_partner_listens = true;
			m_dirty           = true;

			return;
		}

		// someone left, came or changed.
		if( matches( "OnPlayerMachinesDisconnected" ) || matches( "OnPlayerRemoved" ) ) {
			m_partner_ready   = false;
			m_partner_listens = false;
			m_dirty           = true;

			return;
		}

		if( matches( "OnPlayerMachinesConnected" ) || matches( "OnPlayerUpdated" ) ) {
			m_dirty = true;
			return;
		}

		if( !matches( "OnEngineDisconnectReason" ) )
			return;

		// the engine left a map: the server said so, it timed out, or a disconnect command ran.
		const char* const reason = sdk::key_text( m_symbols, event, "reason" );
		log_disconnect( reason );

		// m_state is still the session as it was in the map.
		if( m_sources.m_disconnected )
			m_sources.m_disconnected( m_sources.m_context, disconnect_reason( reason ), m_state );

		m_dirty = true;
	}

	// the texts the engine and the server put in the event (docs/re/coop_lobby.md,
	// "OnEngineDisconnectReason"). the server's end in ".\n", so only their starts count.
	disconnect_reason_t MatchLobby::disconnect_reason( const char* text ) noexcept {
		if( !text )
			return disconnect_reason_t::other;

		if( starts_without_case( text, "Partner disconnected" ) )
			return disconnect_reason_t::partner_left;

		if( starts_without_case( text, "Connection to server timed out" ) )
			return disconnect_reason_t::connection_lost;

		if( starts_without_case( text, "Server shutting down" ) )
			return disconnect_reason_t::server_shutdown;

		return disconnect_reason_t::other;
	}

	std::string MatchLobby::disconnect_line( const char* text, coop_role_t role, const char* map ) {
		const char* words = "a text that isn't the game's own";

		for( const char* known : known_reasons ) {
			if( contains_without_case( text, known ) ) {
				words = known;
				break;
			}
		}

		return std::string{ "[p2sr] the engine left the map: " } + words + " (role " + coop_role_name( role ) + ", map " +
		       map + ")";
	}

	sdk::IMatchSession* MatchLobby::session( ) const noexcept {
		return m_framework ? m_framework->GetMatchSession( ) : nullptr;
	}

	void MatchLobby::read_session( const sdk::key_symbols_t& symbols, const sdk::KeyValues* system,
	                               const sdk::KeyValues* settings, lobby_state_t& state ) {
		state = { };

		// single-player sessions are offline: only an online coop session is a lobby.
		if( !equal_without_case( sdk::key_text( symbols, settings, "system/network" ), "LIVE" ) ||
		    !coop_mode_text( sdk::key_text( symbols, settings, "game/mode" ) ) )
			return;

		state.m_role = session_role( sdk::key_text( symbols, system, "type" ) );
		if( state.m_role == lobby_role_t::none )
			return;

		// the session itself.
		const bool playing = std::strcmp( sdk::key_text( symbols, system, "state" ), "game" ) == 0;

		state.m_phase    = playing ? lobby_phase_t::game : lobby_phase_t::lobby;
		state.m_lobby    = sdk::key_uint64( symbols, system, "xuidReserve" );
		state.m_machines = sdk::key_integer( symbols, settings, "members/numMachines", 1 );
		state.m_partner  = state.m_machines >= 2;
		copy_text( state.m_map, sdk::key_text( symbols, settings, "game/map" ) );
		copy_text( state.m_mode, sdk::key_text( symbols, settings, "game/mode" ) );

		if( !state.m_partner )
			return;

		// who that is. the host is machine 0, and the guest machine 1.
		const bool host = state.m_role == lobby_role_t::host;

		char path[ 48 ];
		std::snprintf( path, sizeof( path ), "members/machine%d/player0/name", host ? 1 : 0 );
		copy_text( state.m_partner_name, sdk::key_text( symbols, settings, path, "Partner" ) );

		const std::uint64_t id = player_id( symbols, settings, !host );
		state.m_partner_id     = id ? id : unknown_partner;
	}

	void MatchLobby::refresh( ) {
		m_dirty                   = false;
		sdk::IMatchSession* found = session( );

		// an error ends the session, as in the stock game. its own error box would do that, but the box is
		// hidden with the stock front end.
		if( m_failed && found ) {
			m_framework->CloseSession( );
			found = session( );
		}

		// what does the session say?
		lobby_state_t state{ };

		if( found )
			read_session( m_symbols, found->GetSessionSystemData( ), found->GetSessionSettings( ), state );

		// there is a lobby: is the partner ready?
		if( state.m_role != lobby_role_t::none ) {
			m_joining = false;
			m_failed  = false;

			// in a new lobby, or with the partner gone, the next guest has to say so again.
			if( !state.m_partner || state.m_lobby != m_state.m_lobby )
				forget_partner( );

			// the host is ready by hosting.
			const bool ready      = m_partner_ready || state.m_role == lobby_role_t::guest;
			state.m_partner_ready = ready && state.m_partner;

			state.m_partner_listens = m_partner_listens;
			state.m_partner_percent = m_partner_percent;
			state.m_offers          = m_offers;
			state.m_offer           = m_offer;
		}
		else {
			// there is none: did it fail, or is it on its way?
			forget_partner( );

			if( m_failed ) {
				m_joining     = false;
				state.m_phase = lobby_phase_t::failed;
				copy_text( state.m_error, m_error );
			}
			else if( m_joining )
				state.m_phase = lobby_phase_t::joining;
		}

		follow_coop( found );

		// the host decides when to start.
		hold_auto_start( state.m_role == lobby_role_t::host && m_enabled.load( std::memory_order_relaxed ) );

		// tell the client only when something changed.
		if( std::memcmp( &state, &m_state, sizeof( state ) ) == 0 )
			return;

		m_state = state;

		if( m_sources.m_changed )
			m_sources.m_changed( m_sources.m_context );
	}

	void MatchLobby::forget_partner( ) noexcept {
		m_partner_ready   = false;
		m_partner_listens = false;
		m_partner_percent = -1;
		m_offers          = 0;
		m_offer           = { };
	}

	// joining a session counts: its map may load before the session says what it is. a workshop map's doesn't: its own
	// folder has to be found.
	void MatchLobby::follow_coop( sdk::IMatchSession* found ) {
		const char* const mode = found ? sdk::key_text( m_symbols, found->GetSessionSettings( ), "game/mode" ) : nullptr;
		const bool        own  = mode && std::strcmp( mode, mode_text( lobby_mode_t::workshop ) ) == 0;
		const bool        coop = m_joining || ( coop_mode_text( mode ) && !own );

		if( coop == m_coop_session )
			return;

		m_coop_session = coop;

		if( m_sources.m_coop )
			m_sources.m_coop( m_sources.m_context, coop );
	}

	// once the guest is ready the game starts the map by itself (CBaseModPanel's handler of
	// ClientReadyToStart), unless ui_lobby_noautostart is set. the engine bridge made that cvar settable.
	void MatchLobby::hold_auto_start( bool hold ) {
		if( hold == m_holding || !m_sources.m_command )
			return;

		if( m_sources.m_command( m_sources.m_context, hold ? "ui_lobby_noautostart 1" : "ui_lobby_noautostart 0" ) )
			m_holding = hold;
	}

	bool MatchLobby::session_text( const char* map, lobby_mode_t mode, bool update, char* out, std::size_t size ) {
		if( !out || size == 0 || !plain_map( map, mode == lobby_mode_t::workshop ) )
			return false;

		// an update goes into the session's settings and to the guest. a new session is what the game's own "play
		// online" creates, but private, so only invited friends join. the game keeps a named map as it is.
		int written{ };

		if( update )
			written = std::snprintf( out, size, "update { game { mode %s map %s } }", mode_text( mode ), map );
		else
			written = std::snprintf(
			    out, size, "system { network LIVE access private } game { mode %s map %s } options { action create }",
			    mode_text( mode ), map );

		return written > 0 && static_cast< std::size_t >( written ) < size;
	}

	bool MatchLobby::host( const char* map, lobby_mode_t mode ) {
		if( !usable( ) || m_state.m_role == lobby_role_t::guest )
			return false;

		// what to tell the game.
		sdk::IMatchSession* current = session( );
		const bool          update  = m_state.m_role == lobby_role_t::host && current;
		char                text[ 256 ];

		if( !session_text( map, mode, update, text, sizeof( text ) ) )
			return false;

		// change the session this game hosts, or create one. the game copies the settings either way.
		bool ran{ };

		if( update ) {
			ran = call_with_tree( current->UpdateSessionSettings, m_symbols, "settings", text );

			// a partner needs nothing for one of the game's own maps.
			if( ran && ( std::strcmp( map, m_state.m_map ) != 0 || std::strcmp( mode_text( mode ), m_state.m_mode ) != 0 ) ) {
				m_partner_ready   = m_partner_listens && mode != lobby_mode_t::workshop;
				m_partner_percent = -1;
			}
		}
		else {
			hold_auto_start( m_enabled.load( std::memory_order_relaxed ) );
			forget_partner( );
			m_failed = false;
			ran      = call_with_tree( m_framework->CreateSession, m_symbols, "settings", text );
		}

		if( !ran )
			return false;

		m_dirty = true;
		return true;
	}

	bool MatchLobby::start( ) {
		if( !usable( ) || m_state.m_role != lobby_role_t::host )
			return false;

		if( m_state.m_phase != lobby_phase_t::lobby || !m_state.m_partner_ready )
			return false;

		// the session's own Start command. an empty "run" runs it on the host itself.
		sdk::IMatchSession* const hosted = session( );
		return hosted && call_with_tree( hosted->Command, m_symbols, "Start", "" );
	}

	bool MatchLobby::leave( ) {
		m_joining = false;
		m_failed  = false;

		if( !m_subscription || !session( ) ) {
			m_dirty = true;
			return false;
		}

		m_framework->CloseSession( );
		m_dirty = true;

		return true;
	}

	// game/mode of each kind of session, as the game's own "play online" has them
	// (docs/re/coop_lobby.md).
	const char* MatchLobby::mode_text( lobby_mode_t mode ) noexcept {
		switch( mode ) {
		case lobby_mode_t::campaign:
			return "coop";
		case lobby_mode_t::workshop:
			return "coop_community";
		default:
			return "coop_challenge";
		}
	}

	bool MatchLobby::outside_courses( const char* map ) noexcept {
		for( const char* other : maps_outside_courses ) {
			if( std::strcmp( map, other ) == 0 )
				return true;
		}

		return false;
	}

	bool MatchLobby::join( std::uint64_t lobby ) {
		if( !usable( ) || !lobby )
			return false;

		// what the game builds for an invite the player accepts.
		char text[ 128 ];
		std::snprintf( text, sizeof( text ), "system { network LIVE } options { action joinsession sessionid %llu }",
		               static_cast< unsigned long long >( lobby ) );

		// this has to be set before the call, which closes any other session and copies the settings.
		m_failed       = false;
		m_error[ 0 ]   = '\0';
		m_joining      = true;
		const bool ran = call_with_tree( m_framework->MatchSession, m_symbols, "settings", text );
		m_joining      = ran;

		if( ran )
			forget_invite( lobby );

		m_dirty = true;
		return ran;
	}

	bool MatchLobby::cheat_marked( const sdk::key_symbols_t& symbols, const sdk::KeyValues* settings ) {
		return settings && sdk::find_key( symbols, settings, "game/sv_cheats" );
	}

	bool MatchLobby::cheat_marked( ) const {
		sdk::IMatchSession* current = m_subscription ? session( ) : nullptr;
		return current && cheat_marked( m_symbols, current->GetSessionSettings( ) );
	}

	bool MatchLobby::clear_cheat_mark( ) {
		sdk::IMatchSession* current = m_subscription ? session( ) : nullptr;
		if( !current || !cheat_marked( m_symbols, current->GetSessionSettings( ) ) )
			return current != nullptr;

		// a guest's settings follow its host's. an offline session has no system data.
		const sdk::KeyValues* system = current->GetSessionSystemData( );
		if( std::strcmp( sdk::key_text( m_symbols, system, "type" ), "client" ) == 0 )
			return false;

		// the session's own update takes it out.
		if( !call_with_tree( current->UpdateSessionSettings, m_symbols, "settings", cheat_mark_delete ) )
			return false;

		m_dirty = true;
		return !cheat_marked( m_symbols, current->GetSessionSettings( ) );
	}

	std::int32_t MatchLobby::maps_complete( ) const {
		sdk::IMatchTitle*    title   = m_framework ? m_framework->GetMatchTitle( ) : nullptr;
		sdk::IMatchSystem*   system  = m_framework ? m_framework->GetMatchSystem( ) : nullptr;
		sdk::IPlayerManager* players = system ? system->GetPlayerManager( ) : nullptr;

		if( !title || !players )
			return -1;

		return maps_complete( title->DescribeTitleDataStorage( ), players->GetLocalPlayer( 0 ) );
	}

	std::int32_t MatchLobby::maps_complete( const sdk::TitleDataFieldsDescription_t* fields,
	                                        sdk::IPlayerLocal*                       player ) {
		static constexpr char prefix[]{ "MP.complete." };

		if( !fields || !player )
			return -1;

		// count the MP.complete values, and those that are set.
		std::int32_t found{ };
		std::int32_t complete{ };

		for( const sdk::TitleDataFieldsDescription_t* field = fields; field->m_szFieldName; ++field ) {
			if( std::strncmp( field->m_szFieldName, prefix, sizeof( prefix ) - 1 ) != 0 )
				continue;

			if( outside_courses( field->m_szFieldName + sizeof( prefix ) - 1 ) )
				continue;

			// each value is one bit, and its offset counts bits.
			if( field->m_eDataType != sdk::TitleDataFieldsDescription_t::single_bit || field->m_numBytesOffset < 0 )
				return -1;

			const std::uint8_t* block = player->GetPlayerTitleData( field->m_iTitleDataBlock );
			if( !block )
				return -1;

			++found;

			if( ( block[ field->m_numBytesOffset / 8 ] & ( 1u << ( field->m_numBytesOffset % 8 ) ) ) != 0 )
				++complete;
		}

		return found ? complete : -1;
	}

	void MatchLobby::print_saved( print_fn_t print, void* context ) const {
		sdk::IMatchTitle*    title   = m_framework ? m_framework->GetMatchTitle( ) : nullptr;
		sdk::IMatchSystem*   system  = m_framework ? m_framework->GetMatchSystem( ) : nullptr;
		sdk::IPlayerManager* players = system ? system->GetPlayerManager( ) : nullptr;

		if( !print )
			return;

		if( !title || !players ||
		    !print_saved( title->DescribeTitleDataStorage( ), players->GetLocalPlayer( 0 ), print, context ) )
			print( context, "saved values: they can't be read" );
	}

	bool MatchLobby::print_saved( const sdk::TitleDataFieldsDescription_t* fields, sdk::IPlayerLocal* player,
	                              print_fn_t print, void* context ) {
		static constexpr char prefix[]{ "MP." };

		if( !fields || !player )
			return false;

		for( const sdk::TitleDataFieldsDescription_t* field = fields; field->m_szFieldName; ++field ) {
			const bool coop = std::strncmp( field->m_szFieldName, prefix, sizeof( prefix ) - 1 ) == 0;
			if( !coop || field->m_eDataType != sdk::TitleDataFieldsDescription_t::single_bit )
				continue;

			// its offset counts bits.
			const std::uint8_t* block = player->GetPlayerTitleData( field->m_iTitleDataBlock );
			if( !block || field->m_numBytesOffset < 0 )
				return false;

			const bool set = ( block[ field->m_numBytesOffset / 8 ] & ( 1u << ( field->m_numBytesOffset % 8 ) ) ) != 0;

			char line[ 96 ];
			std::snprintf( line, sizeof( line ), "saved %s %d", field->m_szFieldName, set ? 1 : 0 );
			print( context, line );
		}

		return true;
	}

	const char* MatchLobby::any_session( ) const noexcept {
		if( !m_framework )
			return "unknown";

		return session( ) ? "1" : "0";
	}

	void MatchLobby::print_status( print_fn_t print, void* context ) const {
		if( !print )
			return;

		// the enums' names, in their order.
		static constexpr const char* roles[]{ "none", "host", "guest" };
		static constexpr const char* phases[]{ "none", "joining", "lobby", "game", "failed" };

		const char* link = m_gave_up ? "unavailable" : "waiting";
		if( m_subscription )
			link = "connected";

		// what it plays, and with whom.
		const char* role    = roles[ static_cast< std::size_t >( m_state.m_role ) ];
		const char* phase   = phases[ static_cast< std::size_t >( m_state.m_phase ) ];
		const char* mode    = m_state.m_mode[ 0 ] ? m_state.m_mode : "none";
		const char* map     = m_state.m_map[ 0 ] ? m_state.m_map : "none";
		const char* partner = m_state.m_partner ? m_state.m_partner_name : "none";
		const char* ready   = m_state.m_partner_ready ? " (ready)" : "";

		char line[ 288 ];
		std::snprintf( line, sizeof( line ),
		               "coop lobby: %s, steam %s, holding auto start %s; session %s, %s, mode %s, map %s, steam lobby "
		               "%s, partner %s%s, cheat mark %s, maps complete %d, any match session %s",
		               link, yes_no( m_friends != nullptr ), yes_no( m_holding ), role, phase, mode, map,
		               yes_no( m_state.m_lobby != 0 ), partner, ready, yes_no( cheat_marked( ) ),
		               static_cast< int >( maps_complete( ) ), any_session( ) );
		print( context, line );
	}

}

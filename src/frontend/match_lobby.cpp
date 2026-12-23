#include "match_lobby.h"

#include "callback.h"
#include "console.h"
#include "engine_signatures.h"
#include "frontend_interface.h"
#include "frontend_signatures.h"
#include "module.h"
#include "text.h"

#include <cstdio>
#include <cstring>

// the coop lobby's match session. match_lobby_steam.cpp has its Steam side.
namespace p2sr {
	namespace {
		// game/mode of each kind of session, as the game's own "play online" has them
		// (docs/re/coop_lobby.md).
		const char* mode_text( lobby_mode_t mode ) noexcept {
			return mode == lobby_mode_t::campaign ? "coop" : "coop_challenge";
		}

		// whether game/mode is a coop session's: coop, coop_challenge or coop_community.
		bool coop_mode_text( const char* mode ) noexcept {
			return mode && std::strncmp( mode, "coop", 4 ) == 0;
		}

		// whether a map's name can go into KeyValues text as one bare word.
		bool plain_map( const char* map ) noexcept {
			if( !map || !*map || std::strlen( map ) >= sizeof( lobby_state_t::m_map ) )
				return false;

			// only letters, digits and '_'.
			for( const char* at = map; *at; ++at ) {
				const char character = lowercase( *at );
				const bool letter    = character >= 'a' && character <= 'z';
				const bool digit     = character >= '0' && character <= '9';
				if( !letter && !digit && character != '_' )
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
			case_sensitive = sdk::key_symbols_t::invalid_symbol;

			if( !create )
				return keys->GetSymbolForString( name, false );

			std::int32_t case_insensitive = sdk::key_symbols_t::invalid_symbol;
			case_sensitive                = keys->GetSymbolForStringCaseSensitive( case_insensitive, name, true );

			return case_insensitive;
		}

		const char* game_symbol_name( void* context, std::int32_t case_sensitive ) {
			return static_cast< sdk::IKeyValuesSystem* >( context )->GetStringForSymbol( case_sensitive );
		}

		// builds the KeyValues text into a tree, which the builder keeps alive for the call, and calls the
		// object's method with it. false without an object, or when the text doesn't build.
		template < typename object_t, typename method_t >
		bool call_with_tree( object_t* object, method_t method, const sdk::key_symbols_t& symbols, const char* root,
		                     const char* text ) {
			sdk::KeyValuesBuilder builder;
			sdk::KeyValues*       tree = object ? builder.build( symbols, root, text ) : nullptr;
			if( !tree )
				return false;

			( object->*method )( tree );
			return true;
		}

	}

	bool MatchLobby::supported( ) noexcept {
		const game::frontend_signatures_t& names = game::portal2_frontend_signatures( );
		return names.matchmaking_module && names.key_values_system_export;
	}

	MatchLobby::~MatchLobby( ) {
		remove( );
	}

	bool MatchLobby::install( const sources_t& sources ) {
		if( !supported( ) || !sources.m_events )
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

		const game::frontend_signatures_t& names = game::portal2_frontend_signatures( );

		// as the process exits, the game's modules may be gone before the client.
		if( m_subscription && names.matchmaking_module && Module{ names.matchmaking_module } )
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
		m_sink              = { };
		m_callback          = { };
		m_friends           = nullptr;
		m_matchmaking       = nullptr;
		m_utils             = nullptr;
		m_state             = { };
		m_joining           = false;
		m_partner_ready     = false;
		m_failed            = false;
		m_error[ 0 ]        = '\0';
		m_invite_count      = 0;
		m_dirty             = false;
	}

	void MatchLobby::fail( const char* why ) {
		m_gave_up = true;
		console_print( "[p2sr] coop_lobby: %s\n", why );

		if( m_sources.m_failed )
			m_sources.m_failed( m_sources.m_context, why );
	}

	bool MatchLobby::connect( ) {
		const game::frontend_signatures_t& names  = game::portal2_frontend_signatures( );
		const game::engine_signatures_t&   engine = game::portal2_engine_signatures( );

		if( !Module{ names.matchmaking_module } )
			return false;

		// the game's match framework.
		m_framework = frontend::find_interface< sdk::IMatchFramework >( names.matchmaking_module );
		if( !m_framework ) {
			fail( "the game's match framework wasn't found; the stock coop lobby stays" );
			return false;
		}

		// its KeyValues, which every call to it takes.
		using key_values_system_fn_t = void*(P2SR_CDECL*)( );
		key_values_system_fn_t key_values_system{ };

		if( engine.vstdlib_module )
			key_values_system = Module{ engine.vstdlib_module }.export_function< key_values_system_fn_t >(
			    names.key_values_system_export );

		m_key_values_system = key_values_system ? static_cast< sdk::IKeyValuesSystem* >( key_values_system( ) )
		                                        : nullptr;
		if( !m_key_values_system ) {
			m_framework = nullptr;
			fail( "the game's KeyValues system wasn't found; the stock coop lobby stays" );

			return false;
		}

		m_symbols = { &game_symbol, &game_symbol_name, m_key_values_system };

		// its events.
		sdk::IMatchEventsSubscription* subscription = m_framework->GetEventsSubscription( );
		if( !subscription ) {
			m_framework = nullptr;
			fail( "the match framework's events weren't found; the stock coop lobby stays" );

			return false;
		}

		// the game calls OnEvent on the game thread, and deletes the event afterwards.
		m_sink_vmt[ 0 ] = reinterpret_cast< void* >( &OnEvent );
		m_sink          = { m_sink_vmt, this };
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

	void P2SR_THISCALL_HOOK MatchLobby::OnEvent( void* self P2SR_EDX, sdk::KeyValues* event ) {
		auto* sink = static_cast< sink_t* >( self );
		if( sink && sink->m_lobby && event )
			sink->m_lobby->on_event( event );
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

		// the guest's game is ready for the map.
		if( matches( "Command::Portal2::ClientReadyToStart" ) ) {
			m_partner_ready = true;
			m_dirty         = true;

			return;
		}

		// someone left, came or changed.
		if( matches( "OnPlayerMachinesDisconnected" ) || matches( "OnPlayerRemoved" ) ) {
			m_partner_ready = false;
			m_dirty         = true;

			return;
		}

		if( matches( "OnPlayerMachinesConnected" ) || matches( "OnPlayerUpdated" ) ) {
			m_dirty = true;
			return;
		}

		if( !matches( "OnEngineDisconnectReason" ) )
			return;

		// the engine left a map: the server said so, it timed out, or a disconnect command ran. m_state is still the
		// session as it was in the map.
		if( m_sources.m_disconnected )
			m_sources.m_disconnected( m_sources.m_context,
			                          disconnect_reason( sdk::key_text( m_symbols, event, "reason" ) ), m_state );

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

		// the partner's name. the host is machine 0, and the guest machine 1.
		char path[ 48 ];
		std::snprintf( path, sizeof( path ), "members/machine%d/player0/name",
		               state.m_role == lobby_role_t::host ? 1 : 0 );
		copy_text( state.m_partner_name, sdk::key_text( symbols, settings, path, "Partner" ) );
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
				m_partner_ready = false;

			// the host is ready by hosting.
			const bool ready      = m_partner_ready || state.m_role == lobby_role_t::guest;
			state.m_partner_ready = ready && state.m_partner;
		}
		else {
			// there is none: did it fail, or is it on its way?
			m_partner_ready = false;

			if( m_failed ) {
				m_joining     = false;
				state.m_phase = lobby_phase_t::failed;
				copy_text( state.m_error, m_error );
			}
			else if( m_joining ) {
				state.m_phase = lobby_phase_t::joining;
			}
		}

		// the host decides when to start.
		hold_auto_start( state.m_role == lobby_role_t::host && m_enabled.load( std::memory_order_relaxed ) );

		// tell the client only when something changed.
		if( std::memcmp( &state, &m_state, sizeof( state ) ) == 0 )
			return;

		m_state = state;

		if( m_sources.m_changed )
			m_sources.m_changed( m_sources.m_context );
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
		if( !out || size == 0 || !plain_map( map ) )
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
		char                text[ 192 ];

		if( !session_text( map, mode, update, text, sizeof( text ) ) )
			return false;

		// change the session this game hosts, or create one. the game copies the settings either way.
		bool ran{ };

		if( update ) {
			ran = call_with_tree( current, &sdk::IMatchSession::UpdateSessionSettings, m_symbols, "settings", text );
		}
		else {
			hold_auto_start( m_enabled.load( std::memory_order_relaxed ) );
			m_partner_ready = false;
			m_failed        = false;
			ran = call_with_tree( m_framework, &sdk::IMatchFramework::CreateSession, m_symbols, "settings", text );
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
		return call_with_tree( session( ), &sdk::IMatchSession::Command, m_symbols, "Start", "" );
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
		const bool ran = call_with_tree( m_framework, &sdk::IMatchFramework::MatchSession, m_symbols, "settings",
		                                 text );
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
		if( !call_with_tree( current, &sdk::IMatchSession::UpdateSessionSettings, m_symbols, "settings",
		                     cheat_mark_delete ) )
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

		char line[ 256 ];
		std::snprintf( line, sizeof( line ),
		               "coop lobby: %s, steam %s, holding auto start %s; session %s, %s, mode %s, map %s, steam lobby "
		               "%s, partner %s%s, cheat mark %s, maps complete %d",
		               link, yes_no( m_friends != nullptr ), yes_no( m_holding ), role, phase, mode, map,
		               yes_no( m_state.m_lobby != 0 ), partner, ready, yes_no( cheat_marked( ) ),
		               static_cast< int >( maps_complete( ) ) );
		print( context, line );
	}

}

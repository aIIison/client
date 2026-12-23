#include "match_lobby.h"

#include "console.h"
#include "engine_signatures.h"
#include "frontend_interface.h"
#include "frontend_signatures.h"
#include "module.h"
#include "text.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

namespace p2sr {
	namespace {
		// Steam's LobbyInvite_t (k_iSteamMatchmakingCallbacks + 3).
		constexpr std::int32_t lobby_invite_callback{ 503 };
		static_assert( sizeof( MatchLobby::steam_invite_t ) == 24, "Steam's LobbyInvite_t is three 64-bit IDs" );

		// Steam's EAccountType k_EAccountTypeChat, in bits 52-55 of a
		// CSteamID: what a lobby's ID is.
		constexpr std::uint64_t account_type_chat{ 8 };

		// CCallbackBase's flag that Steam's RegisterCallback sets.
		constexpr std::uint8_t callback_registered{ 0x01 };

		// Steam's EFriendFlags k_EFriendFlagImmediate: real friends only.
		constexpr int friend_flag_immediate{ 0x04 };

		// game/mode of each kind of session, as the game's own "play online"
		// asks for them (docs/re/coop_lobby.md).
		const char* mode_text( lobby_mode_t mode ) noexcept {
			return mode == lobby_mode_t::campaign ? "coop" : "coop_challenge";
		}

		// game/mode of a coop session: coop, coop_challenge, coop_community.
		bool coop_mode_text( const char* mode ) noexcept {
			return mode && std::strncmp( mode, "coop", 4 ) == 0;
		}

		// a map name that may go into KeyValues text as one bare word.
		bool plain_map( const char* map ) noexcept {
			if( !map || !*map || std::strlen( map ) >= sizeof( lobby_state_t::m_map ) )
				return false;

			for( const char* at = map; *at; ++at ) {
				const char c = *at;
				if( !( ( c >= 'a' && c <= 'z' ) || ( c >= 'A' && c <= 'Z' ) || ( c >= '0' && c <= '9' ) || c == '_' ) )
					return false;
			}

			return true;
		}

		template < typename function_t >
		function_t steam_export( const char* name ) noexcept {
			const char* module = game::portal2_frontend_signatures( ).steam_api_module;
			return module ? Module{ module }.export_function< function_t >( name ) : nullptr;
		}

		// The finish screen can compare times even when the lobby is disabled.
		void* steam_interface( const char* name ) {
			using interface_fn_t = void*(P2SR_CDECL*)( );
			const auto get       = steam_export< interface_fn_t >( name );

			return get ? get( ) : nullptr;
		}

		struct friend_list_t {
			using index_fn_t = std::uint64_t( P2SR_CDECL* )( void* self, int index, int flags );
			int        m_count;
			index_fn_t m_index;
		};

		friend_list_t friend_list( void* friends ) {
			using count_fn_t = int( P2SR_CDECL* )( void* self, int flags );
			const auto count = steam_export< count_fn_t >( "SteamAPI_ISteamFriends_GetFriendCount" );
			const auto index = steam_export< friend_list_t::index_fn_t >( "SteamAPI_ISteamFriends_GetFriendByIndex" );

			return { friends && count && index ? count( friends, friend_flag_immediate ) : -1, index };
		}

		// the game's KeyValues symbol table, for sdk::key_symbols_t.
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

		// builds the KeyValues text as the tree the method takes, and calls it
		// with the tree. the builder keeps the tree alive for the call. false
		// when there is no object or the text doesn't build.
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

		// connected or not, frames refresh the state after an event.
		return m_sources.m_events->add_listener< frame_event_t >( &on_frame, this );
	}

	void MatchLobby::remove( ) {
		if( m_sources.m_events )
			m_sources.m_events->remove_listeners( this );

		const game::frontend_signatures_t& names = game::portal2_frontend_signatures( );

		// at process exit the game's modules may be gone before the client.
		if( m_subscription && names.matchmaking_module && Module{ names.matchmaking_module } )
			m_subscription->Unsubscribe( &m_sink );

		if( ( m_callback.m_flags & callback_registered ) != 0 ) {
			using unregister_fn_t = void( P2SR_CDECL* )( void* callback );
			if( const auto unregister = steam_export< unregister_fn_t >( "SteamAPI_UnregisterCallback" ) )
				unregister( &m_callback );
		}

		hold_auto_start( false );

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

		m_framework = frontend::find_interface< sdk::IMatchFramework >( names.matchmaking_module );
		if( !m_framework ) {
			fail( "the game's match framework wasn't found; the stock coop lobby stays" );
			return false;
		}

		using key_values_system_fn_t = void*(P2SR_CDECL*)( );
		const auto key_values_system = engine.vstdlib_module
		                                   ? Module{ engine.vstdlib_module }.export_function< key_values_system_fn_t >(
		                                         names.key_values_system_export )
		                                   : nullptr;

		m_key_values_system = key_values_system ? static_cast< sdk::IKeyValuesSystem* >( key_values_system( ) )
		                                        : nullptr;
		if( !m_key_values_system ) {
			m_framework = nullptr;
			fail( "the game's KeyValues system wasn't found; the stock coop lobby stays" );

			return false;
		}

		m_symbols = { &game_symbol, &game_symbol_name, m_key_values_system };

		sdk::IMatchEventsSubscription* subscription = m_framework->GetEventsSubscription( );
		if( !subscription ) {
			m_framework = nullptr;
			fail( "the match framework's events weren't found; the stock coop lobby stays" );

			return false;
		}

		// the sink's one slot is OnEvent; the game calls it on the game thread
		// with an event it deletes afterwards.
		m_sink_vmt[ 0 ] = reinterpret_cast< void* >( &OnEvent );
		m_sink          = { m_sink_vmt, this };
		subscription->Subscribe( &m_sink );
		m_subscription = subscription;

		connect_steam( );
		m_dirty = true;

		return true;
	}

	// invites and the friends list; without them the lobby still hosts,
	// joins through the Steam overlay's own invite and starts.
	void MatchLobby::connect_steam( ) {
		using interface_fn_t   = void*(P2SR_CDECL*)( );
		using register_fn_t    = void( P2SR_CDECL* )( void* callback, std::int32_t id );
		const auto friends     = steam_export< interface_fn_t >( "SteamAPI_SteamFriends_v017" );
		const auto matchmaking = steam_export< interface_fn_t >( "SteamAPI_SteamMatchmaking_v009" );
		const auto utils       = steam_export< interface_fn_t >( "SteamAPI_SteamUtils_v010" );

		const auto add = steam_export< register_fn_t >( "SteamAPI_RegisterCallback" );
		if( !friends || !matchmaking || !utils || !add ) {
			console_print( "[p2sr] coop_lobby: the Steam API's friends and invites weren't found; invite through the "
			               "Steam overlay\n" );

			return;
		}

		m_friends     = friends( );
		m_matchmaking = matchmaking( );

		m_utils = utils( );
		if( !m_friends || !m_matchmaking || !m_utils ) {
			m_friends = m_matchmaking = m_utils = nullptr;
			return;
		}

		const game::frontend_signatures_t& names               = game::portal2_frontend_signatures( );
		m_callback_vmt[ names.steam_callback_run_slot ]        = reinterpret_cast< void* >( &RunInvite );
		m_callback_vmt[ names.steam_callback_run_result_slot ] = reinterpret_cast< void* >( &RunInviteResult );
		m_callback_vmt[ names.steam_callback_size_slot ]       = reinterpret_cast< void* >( &InviteSize );
		m_callback                                             = { m_callback_vmt, 0, lobby_invite_callback, this };

		// Steam sets the registered flag and the ID itself.
		add( &m_callback, lobby_invite_callback );
	}

	void MatchLobby::on_frame( void* context, const frame_event_t& ) {
		auto& lobby = *static_cast< MatchLobby* >( context );
		if( !lobby.m_subscription ) {
			if( lobby.m_gave_up || lobby.m_frames++ % find_interval_frames != 0 )
				return;

			if( !lobby.connect( ) )
				return;
		}

		if( lobby.m_dirty )
			lobby.refresh( );
	}

	void P2SR_THISCALL_HOOK MatchLobby::OnEvent( void* self P2SR_EDX, sdk::KeyValues* event ) {
		auto* sink = static_cast< sink_t* >( self );
		if( sink && sink->m_lobby && event )
			sink->m_lobby->on_event( event );
	}

	void MatchLobby::run_invite( void* self, const void* data ) {
		auto* callback = static_cast< steam_callback_t* >( self );
		if( !callback || !callback->m_lobby || !data )
			return;

		steam_invite_t invite{ };
		std::memcpy( &invite, data, sizeof( invite ) );
		callback->m_lobby->on_invite( invite );
	}

	void P2SR_THISCALL_HOOK MatchLobby::RunInvite( void* self P2SR_EDX, void* data ) {
		run_invite( self, data );
	}

	// Steam calls this one for call results only; an invite is a plain callback.
	void P2SR_THISCALL_HOOK MatchLobby::RunInviteResult( void* self P2SR_EDX, void* data, bool, std::uint64_t ) {
		run_invite( self, data );
	}

	std::int32_t P2SR_THISCALL_HOOK MatchLobby::InviteSize( void* P2SR_EDX ) {
		return static_cast< std::int32_t >( sizeof( steam_invite_t ) );
	}

	// the events that change what the lobby shows. the event is the game's
	// and gone after this returns, so only flags are kept; the session is
	// read again on the next frame.
	void MatchLobby::on_event( const sdk::KeyValues* event ) {
		const char* name = sdk::key_name( m_symbols, event );
		if( std::strcmp( name, "OnMatchSessionUpdate" ) == 0 ) {
			const char* state = sdk::key_text( m_symbols, event, "state" );
			if( std::strcmp( state, "progress" ) == 0 )
				return;

			if( std::strcmp( state, "error" ) == 0 ) {
				m_failed = true;
				copy_text( m_error, m_joining ? "Couldn't join the session: it may be full or gone"
				                              : "The session reported an error" );
			}

			m_dirty = true;
		}
		else if( std::strcmp( name, "Command::Portal2::ClientReadyToStart" ) == 0 ) {
			// the guest's game is ready for the map: the stock readiness.
			m_partner_ready = true;
			m_dirty         = true;
		}
		else if( std::strcmp( name, "OnPlayerMachinesDisconnected" ) == 0 ||
		         std::strcmp( name, "OnPlayerRemoved" ) == 0 ) {
			m_partner_ready = false;
			m_dirty         = true;
		}
		else if( std::strcmp( name, "OnPlayerMachinesConnected" ) == 0 ||
		         std::strcmp( name, "OnPlayerUpdated" ) == 0 ) {
			m_dirty = true;
		}
		else if( std::strcmp( name, "OnEngineDisconnectReason" ) == 0 ) {
			// the engine left a map with a reason: the server's, a timeout,
			// or a disconnect command's argument. m_state is still the
			// session as it was in the map.
			if( m_sources.m_disconnected )
				m_sources.m_disconnected( m_sources.m_context,
				                          disconnect_reason( sdk::key_text( m_symbols, event, "reason" ) ), m_state );

			m_dirty = true;
		}
	}

	// the texts the engine and the server put in the event (docs/re/coop_lobby.md,
	// "OnEngineDisconnectReason"); a message from the server ends in ".\n".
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

	bool MatchLobby::portal2_game( std::uint64_t game ) noexcept {
		// a CGameID: the app in the low 24 bits.
		return ( game & 0xffffff ) == portal2_app_id;
	}

	const char* MatchLobby::invite_refusal( const steam_invite_t& invite, int relationship ) noexcept {
		if( !portal2_game( invite.m_game ) )
			return "it is for another game";

		if( ( ( invite.m_lobby >> 52 ) & 0xf ) != account_type_chat )
			return "it isn't for a Steam lobby";

		if( relationship != friend_relationship )
			return "the sender isn't a friend";

		return nullptr;
	}

	// Steam hands the running game every lobby invite, other games' too
	// (strangers and bots send those): only a friend's Portal 2 one shows.
	void MatchLobby::on_invite( const steam_invite_t& steam_invite ) {
		using relationship_fn_t = int( P2SR_CDECL* )( void* self, std::uint64_t id );
		const auto relation     = steam_export< relationship_fn_t >( "SteamAPI_ISteamFriends_GetFriendRelationship" );
		const int  known        = m_friends && relation ? relation( m_friends, steam_invite.m_from ) : -1;

		const char* refusal = invite_refusal( steam_invite, known );
		if( refusal ) {
			console_detail( "[p2sr] coop_lobby: an invite was dropped: %s\n", refusal );
			return;
		}

		const std::uint64_t from  = steam_invite.m_from;
		const std::uint64_t lobby = steam_invite.m_lobby;
		forget_invite( lobby );

		if( m_invite_count == max_invites ) {
			std::memmove( m_invites, m_invites + 1, sizeof( lobby_invite_t ) * ( max_invites - 1 ) );
			--m_invite_count;
		}

		lobby_invite_t& invite = m_invites[ m_invite_count++ ];
		invite                 = { from, lobby, {} };
		using name_fn_t        = const char*(P2SR_CDECL*)( void* self, std::uint64_t id );
		const auto  name_of    = steam_export< name_fn_t >( "SteamAPI_ISteamFriends_GetFriendPersonaName" );
		const char* name       = m_friends && name_of ? name_of( m_friends, from ) : nullptr;
		copy_text( invite.m_name, name && *name ? name : "A friend" );

		if( m_sources.m_changed )
			m_sources.m_changed( m_sources.m_context );
	}

	void MatchLobby::forget_invite( std::uint64_t lobby ) noexcept {
		for( std::size_t index = 0; index < m_invite_count; ++index ) {
			if( m_invites[ index ].m_lobby != lobby )
				continue;

			std::memmove( m_invites + index, m_invites + index + 1,
			              sizeof( lobby_invite_t ) * ( m_invite_count - index - 1 ) );
			--m_invite_count;

			return;
		}
	}

	std::size_t MatchLobby::invites( lobby_invite_t* out, std::size_t capacity ) const {
		const std::size_t count = std::min( capacity, m_invite_count );
		if( out && count )
			std::memcpy( out, m_invites + ( m_invite_count - count ), sizeof( lobby_invite_t ) * count );

		return out ? count : 0;
	}

	sdk::IMatchSession* MatchLobby::session( ) const noexcept {
		return m_framework ? m_framework->GetMatchSession( ) : nullptr;
	}

	void MatchLobby::read_session( const sdk::key_symbols_t& symbols, const sdk::KeyValues* system,
	                               const sdk::KeyValues* settings, lobby_state_t& state ) {
		state = { };

		// the single-player sessions (challenge mode, the campaign) are
		// offline; only an online coop session is a lobby.
		if( !equal_without_case( sdk::key_text( symbols, settings, "system/network" ), "LIVE" ) ||
		    !coop_mode_text( sdk::key_text( symbols, settings, "game/mode" ) ) )
			return;

		const char* type = sdk::key_text( symbols, system, "type" );

		state.m_role = std::strcmp( type, "host" ) == 0     ? lobby_role_t::host
		               : std::strcmp( type, "client" ) == 0 ? lobby_role_t::guest
		                                                    : lobby_role_t::none;
		if( state.m_role == lobby_role_t::none )
			return;

		state.m_phase    = std::strcmp( sdk::key_text( symbols, system, "state" ), "game" ) == 0 ? lobby_phase_t::game
		                                                                                         : lobby_phase_t::lobby;
		state.m_lobby    = sdk::key_uint64( symbols, system, "xuidReserve" );
		state.m_machines = sdk::key_integer( symbols, settings, "members/numMachines", 1 );
		state.m_partner  = state.m_machines >= 2;
		copy_text( state.m_map, sdk::key_text( symbols, settings, "game/map" ) );
		copy_text( state.m_mode, sdk::key_text( symbols, settings, "game/mode" ) );

		if( !state.m_partner )
			return;

		// the host is machine 0, the guest machine 1.
		char path[ 48 ];
		std::snprintf( path, sizeof( path ), "members/machine%d/player0/name",
		               state.m_role == lobby_role_t::host ? 1 : 0 );
		copy_text( state.m_partner_name, sdk::key_text( symbols, settings, path, "Partner" ) );
	}

	void MatchLobby::refresh( ) {
		m_dirty                   = false;
		sdk::IMatchSession* found = session( );

		// an error ends the session the stock way: the game's own error box
		// would close it, but that box is hidden with the stock front end.
		if( m_failed && found ) {
			m_framework->CloseSession( );
			found = session( );
		}

		lobby_state_t state{ };

		if( found )
			read_session( m_symbols, found->GetSessionSystemData( ), found->GetSessionSettings( ), state );

		if( state.m_role != lobby_role_t::none ) {
			m_joining = false;
			m_failed  = false;

			// a new lobby or a partner gone: the next guest says it is ready again.
			if( !state.m_partner || state.m_lobby != m_state.m_lobby )
				m_partner_ready = false;

			// a guest's partner is the host, who is ready by hosting.
			state.m_partner_ready = state.m_role == lobby_role_t::guest ? state.m_partner
			                                                            : m_partner_ready && state.m_partner;
		}
		else {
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

		hold_auto_start( state.m_role == lobby_role_t::host && m_enabled.load( std::memory_order_relaxed ) );

		if( std::memcmp( &state, &m_state, sizeof( state ) ) == 0 )
			return;

		m_state = state;

		if( m_sources.m_changed )
			m_sources.m_changed( m_sources.m_context );
	}

	// the game starts the map by itself once the guest says it is ready
	// (CBaseModPanel's handler of ClientReadyToStart) unless
	// ui_lobby_noautostart is set; the engine bridge made it settable.
	void MatchLobby::hold_auto_start( bool hold ) {
		if( hold == m_holding || !m_sources.m_command )
			return;

		if( m_sources.m_command( m_sources.m_context, hold ? "ui_lobby_noautostart 1" : "ui_lobby_noautostart 0" ) )
			m_holding = hold;
	}

	bool MatchLobby::session_text( const char* map, lobby_mode_t mode, bool update, char* out, std::size_t size ) {
		if( !out || size == 0 || !plain_map( map ) )
			return false;

		// an update is merged into the session's settings and sent to the
		// guest; a new session is what the game's own "play online" creates,
		// private, so only invited friends join. the title keeps a named map
		// as it is: it only fills in "default".
		const int written =
		    update ? std::snprintf( out, size, "update { game { mode %s map %s } }", mode_text( mode ), map )
		           : std::snprintf(
		                 out, size,
		                 "system { network LIVE access private } game { mode %s map %s } options { action create }",
		                 mode_text( mode ), map );

		return written > 0 && static_cast< std::size_t >( written ) < size;
	}

	bool MatchLobby::host( const char* map, lobby_mode_t mode ) {
		if( !usable( ) || m_state.m_role == lobby_role_t::guest )
			return false;

		sdk::IMatchSession* current = session( );
		const bool          update  = m_state.m_role == lobby_role_t::host && current;
		char                text[ 192 ];

		if( !session_text( map, mode, update, text, sizeof( text ) ) )
			return false;

		if( update ) {
			if( !call_with_tree( current, &sdk::IMatchSession::UpdateSessionSettings, m_symbols, "settings", text ) )
				return false;
		}
		else {
			// the framework copies the settings.
			hold_auto_start( m_enabled.load( std::memory_order_relaxed ) );
			m_partner_ready = false;
			m_failed        = false;

			if( !call_with_tree( m_framework, &sdk::IMatchFramework::CreateSession, m_symbols, "settings", text ) )
				return false;
		}

		m_dirty = true;
		return true;
	}

	bool MatchLobby::start( ) {
		if( !usable( ) || m_state.m_role != lobby_role_t::host || m_state.m_phase != lobby_phase_t::lobby ||
		    !m_state.m_partner_ready )
			return false;

		// an empty "run" runs the command on the host itself.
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

		// what the game's own invite accept builds; MatchSession closes any
		// session first and copies the settings.
		char text[ 128 ];
		std::snprintf( text, sizeof( text ), "system { network LIVE } options { action joinsession sessionid %llu }",
		               static_cast< unsigned long long >( lobby ) );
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

	bool MatchLobby::invite_overlay( ) {
		using enabled_fn_t = bool( P2SR_CDECL* )( void* self );
		using dialog_fn_t  = void( P2SR_CDECL* )( void* self, std::uint64_t lobby );
		const auto enabled = steam_export< enabled_fn_t >( "SteamAPI_ISteamUtils_IsOverlayEnabled" );
		const auto dialog  = steam_export< dialog_fn_t >( "SteamAPI_ISteamFriends_ActivateGameOverlayInviteDialog" );

		if( !usable( ) || !m_friends || m_state.m_role != lobby_role_t::host || !m_state.m_lobby || !enabled ||
		    !dialog || !enabled( m_utils ) )
			return false;

		dialog( m_friends, m_state.m_lobby );
		return true;
	}

	bool MatchLobby::invite( std::uint64_t friend_id ) {
		using invite_fn_t = bool( P2SR_CDECL* )( void* self, std::uint64_t lobby, std::uint64_t invitee );
		const auto send   = steam_export< invite_fn_t >( "SteamAPI_ISteamMatchmaking_InviteUserToLobby" );
		if( !usable( ) || !m_matchmaking || !send || !friend_id || m_state.m_role != lobby_role_t::host ||
		    !m_state.m_lobby )
			return false;

		return send( m_matchmaking, m_state.m_lobby, friend_id );
	}

	bool MatchLobby::friend_ids( std::vector< std::uint64_t >& ids ) const {
		ids.clear( );
		void* friends = m_friends ? m_friends : steam_interface( "SteamAPI_SteamFriends_v017" );

		const auto list = friend_list( friends );
		if( list.m_count < 0 )
			return false;

		ids.reserve( static_cast< std::size_t >( list.m_count ) );

		for( int at = 0; at < list.m_count; ++at ) {
			const std::uint64_t id = list.m_index( friends, at, friend_flag_immediate );
			if( id )
				ids.push_back( id );
		}

		return true;
	}

	std::size_t MatchLobby::friends( lobby_friend_t* out, std::size_t capacity ) const {
		using state_fn_t  = int( P2SR_CDECL* )( void* self, std::uint64_t id );
		using name_fn_t   = const char*(P2SR_CDECL*)( void* self, std::uint64_t id );
		using played_fn_t = bool( P2SR_CDECL* )( void* self, std::uint64_t id, void* info );
		const auto state  = steam_export< state_fn_t >( "SteamAPI_ISteamFriends_GetFriendPersonaState" );
		const auto name   = steam_export< name_fn_t >( "SteamAPI_ISteamFriends_GetFriendPersonaName" );
		const auto played = steam_export< played_fn_t >( "SteamAPI_ISteamFriends_GetFriendGamePlayed" );

		const auto list = friend_list( m_friends );
		if( !out || !capacity || !state || !name || !played || list.m_count < 0 )
			return 0;

		// online friends only (persona state 0 is offline), Portal 2 players
		// first: a full list keeps them.
		std::size_t found = 0;

		for( int pass = 0; pass < 2; ++pass ) {
			for( int at = 0; at < list.m_count && found < capacity; ++at ) {
				const std::uint64_t id = list.m_index( m_friends, at, friend_flag_immediate );
				if( !id || state( m_friends, id ) == 0 )
					continue;

				// FriendGameInfo_t: the game ID first, its low 24 bits the app.
				std::uint8_t  info[ 32 ]{ };
				std::uint64_t game{ };
				const bool    playing = played( m_friends, id, info );
				std::memcpy( &game, info, sizeof( game ) );

				const bool in_game = playing && portal2_game( game );
				if( in_game != ( pass == 0 ) )
					continue;

				lobby_friend_t& entry = out[ found++ ];
				entry                 = { id, { }, in_game };
				const char* persona   = name( m_friends, id );
				copy_text( entry.m_name, persona && *persona ? persona : "Friend" );
			}
		}

		std::sort( out, out + found, []( const lobby_friend_t& left, const lobby_friend_t& right ) {
			if( left.m_in_game != right.m_in_game )
				return left.m_in_game;

			for( const char *a = left.m_name, *b = right.m_name;; ++a, ++b ) {
				const char x = lowercase( *a ), y = lowercase( *b );
				if( x != y || !x )
					return x < y;
			}
		} );
		return found;
	}

	avatar_status_t MatchLobby::avatar( std::uint64_t id, avatar_t& out ) const {
		using avatar_fn_t  = int( P2SR_CDECL* )( void* self, std::uint64_t id );
		using ask_fn_t     = bool( P2SR_CDECL* )( void* self, std::uint64_t id, bool name_only );
		using size_fn_t    = bool( P2SR_CDECL* )( void* self, int image, std::uint32_t* width, std::uint32_t* height );
		using rgba_fn_t    = bool( P2SR_CDECL* )( void* self, int image, std::uint8_t* buffer, int size );
		const auto ask     = steam_export< ask_fn_t >( "SteamAPI_ISteamFriends_RequestUserInformation" );
		const auto small   = steam_export< avatar_fn_t >( "SteamAPI_ISteamFriends_GetSmallFriendAvatar" );
		const auto size    = steam_export< size_fn_t >( "SteamAPI_ISteamUtils_GetImageSize" );
		const auto rgba    = steam_export< rgba_fn_t >( "SteamAPI_ISteamUtils_GetImageRGBA" );
		void*      friends = m_friends ? m_friends : steam_interface( "SteamAPI_SteamFriends_v017" );

		void* utils = m_utils ? m_utils : steam_interface( "SteamAPI_SteamUtils_v010" );
		if( !id || !friends || !utils || !ask || !small || !size || !rgba )
			return avatar_status_t::none;

		// a user who isn't a friend is unknown to Steam until it is asked for
		// their information (the picture too, not only the name); for a friend
		// it has it already and the call does nothing.
		ask( friends, id, false );

		// 0 until Steam has the picture (it fetches it on this call), -1
		// while a large one loads; small ones are usually there at once.
		const int image = small( friends, id );
		if( image <= 0 )
			return avatar_status_t::pending;

		constexpr auto side = static_cast< std::uint32_t >( avatar_t::max_side );
		std::uint32_t  width{ };

		std::uint32_t height{ };
		if( !size( utils, image, &width, &height ) || width == 0 || height == 0 || width > side || height > side )
			return avatar_status_t::none;

		if( !rgba( utils, image, out.m_rgba, static_cast< int >( width * height * 4 ) ) )
			return avatar_status_t::none;

		out.m_width  = static_cast< std::int32_t >( width );
		out.m_height = static_cast< std::int32_t >( height );

		return avatar_status_t::ready;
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

		// a guest's settings follow its host's; an offline session has no
		// system data.
		const sdk::KeyValues* system = current->GetSessionSystemData( );
		if( std::strcmp( sdk::key_text( m_symbols, system, "type" ), "client" ) == 0 )
			return false;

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

		return title && players ? maps_complete( title->DescribeTitleDataStorage( ), players->GetLocalPlayer( 0 ) )
		                        : -1;
	}

	std::int32_t MatchLobby::maps_complete( const sdk::TitleDataFieldsDescription_t* fields,
	                                        sdk::IPlayerLocal*                       player ) {
		static constexpr char prefix[]{ "MP.complete." };

		if( !fields || !player )
			return -1;

		std::int32_t found{ };
		std::int32_t complete{ };

		for( const sdk::TitleDataFieldsDescription_t* field = fields; field->m_szFieldName; ++field ) {
			if( std::strncmp( field->m_szFieldName, prefix, sizeof( prefix ) - 1 ) != 0 )
				continue;

			const std::uint8_t* block = field->m_eDataType == sdk::TitleDataFieldsDescription_t::single_bit &&
			                                    field->m_numBytesOffset >= 0
			                                ? player->GetPlayerTitleData( field->m_iTitleDataBlock )
			                                : nullptr;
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

		static constexpr const char* roles[]{ "none", "host", "guest" };
		static constexpr const char* phases[]{ "none", "joining", "lobby", "game", "failed" };
		char                         line[ 256 ];
		const char*                  link = m_subscription ? "connected" : m_gave_up ? "unavailable" : "waiting";
		std::snprintf( line, sizeof( line ),
		               "coop lobby: %s, steam %s, holding auto start %s; session %s, %s, mode %s, map %s, steam lobby "
		               "%s, partner %s%s, cheat mark %s, maps complete %d",
		               link, m_friends ? "yes" : "no", m_holding ? "yes" : "no",
		               roles[ static_cast< std::size_t >( m_state.m_role ) ],
		               phases[ static_cast< std::size_t >( m_state.m_phase ) ],
		               m_state.m_mode[ 0 ] ? m_state.m_mode : "none", m_state.m_map[ 0 ] ? m_state.m_map : "none",
		               m_state.m_lobby ? "yes" : "no", m_state.m_partner ? m_state.m_partner_name : "none",
		               m_state.m_partner_ready ? " (ready)" : "", cheat_marked( ) ? "yes" : "no",
		               static_cast< int >( maps_complete( ) ) );
		print( context, line );
	}

}

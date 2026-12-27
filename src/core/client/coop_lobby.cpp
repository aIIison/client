#include "coop_part.h"

#include "console.h"
#include "events.h"
#include "feature_table.h"
#include "game_part.h"
#include "game_state.h"
#include "loading_part.h"
#include "menus_part.h"
#include "mod_loader.h"
#include "part_callbacks.h"
#include "run_part.h"
#include "text.h"
#include "ui.h"
#include "update_check/update_check.h"

#include <cstdint>
#include <cstring>

// the coop lobby with its match session, the host swap and the chat.
namespace p2sr {

	namespace {
		template < auto function >
		constexpr auto lobby_callback = coop_callback< &CoopPart::m_match_lobby, function >;

		template < auto function >
		constexpr auto screen_callback = coop_callback< &CoopPart::m_coop_lobby, function >;
	}

	// -- the lobby --

	// the browser's coop Play and Practice open it, and so does a session joined from the
	// Steam overlay. where it can't work, the row is unavailable and the stock flow stays.
	void CoopPart::install_coop_lobby( ) {
		m_client->require_ui( feature_t::coop_lobby, coop_lobby::CoopLobbyScreen::document,
		                      []( Client& client ) { return client.coop( ).start_lobby( ); } );

		install_host_swap( );
	}

	bool CoopPart::start_lobby( ) {
		// a host's progress reset is the guest's too.
		if( m_client->feature_available( feature_t::coop_link ) )
			m_coop_link.set_reset_listener( screen_callback< &coop_lobby::CoopLobbyScreen::reset_by_host >, m_client );

		// the screen.
		coop_lobby::CoopLobbyScreen::sources_t screen{ };
		screen.m_ui      = &m_client->ui( );
		screen.m_events  = &m_client->events( );
		screen.m_state   = &m_client->game_state( );
		screen.m_config  = &m_client->config( );
		screen.m_actions = lobby_actions( );

		if( !m_coop_lobby.install( screen ) )
			return false;

		// the game's match session behind it, and what goes before one.
		return m_lobby_gate.install( gate_sources( ) ) && m_match_lobby.install( match_sources( ) );
	}

	coop_lobby::coop_lobby_actions_t CoopPart::lobby_actions( ) const {
		coop_lobby::coop_lobby_actions_t actions{ };
		actions.m_context = m_client;

		// the session.
		actions.m_state    = coop_callback< &CoopPart::lobby_state >;
		actions.m_host     = coop_callback< &CoopPart::m_lobby_gate, &coop_lobby::LobbyGate::host >;
		actions.m_start    = coop_callback< &CoopPart::start_session >;
		actions.m_join     = coop_callback< &CoopPart::m_lobby_gate, &coop_lobby::LobbyGate::join >;
		actions.m_leave    = lobby_callback< &MatchLobby::leave >;
		actions.m_set_mode = member_callback< &Client::set_mode >;

		// the friends to invite.
		actions.m_friends        = lobby_callback< &MatchLobby::friends >;
		actions.m_avatar         = lobby_callback< &MatchLobby::avatar >;
		actions.m_invite         = lobby_callback< &MatchLobby::invite >;
		actions.m_invites        = lobby_callback< &MatchLobby::invites >;
		actions.m_invite_overlay = lobby_callback< &MatchLobby::invite_overlay >;

		// the progress reset, through the game's own commands.
		actions.m_command    = member_callback< &Client::run_command >;
		actions.m_leave_map  = member_callback< &Client::menus, &MenusPart::leave_map >;
		actions.m_set_global = engine_callback< &EngineBridge::set_server_global >;
		actions.m_partner    = engine_callback< &EngineBridge::coop_partner >;
		actions.m_progress   = coop_callback< &CoopPart::coop_progress >;

		actions.m_workshop = workshop_actions( );

		// and a partner on the client resets with it.
		if( m_client->feature_available( feature_t::coop_link ) ) {
			actions.m_send_reset      = link_callback< &coop::Link::send_reset >;
			actions.m_reset_confirmed = link_callback< &coop::Link::reset_confirmed >;
		}

		return actions;
	}

	// a full run with a recorded partner ends, and its map is left, before there is a session.
	coop_lobby::LobbyGate::sources_t CoopPart::gate_sources( ) const {
		coop_lobby::LobbyGate::sources_t sources{ };
		sources.m_events  = &m_client->events( );
		sources.m_context = m_client;

		// the level.
		sources.m_holds = coop_callback< &CoopPart::m_partner_session, &partner_session::PartnerSession::holds_level >;
		sources.m_leave = coop_callback< &CoopPart::m_partner_session, &partner_session::PartnerSession::leave_level >;

		// the lobby after it.
		sources.m_host   = coop_callback< &CoopPart::host_lobby >;
		sources.m_join   = coop_callback< &CoopPart::join_lobby >;
		sources.m_show   = coop_callback< &CoopPart::show_new_lobby >;
		sources.m_notice = &show_toast< toast_t::info >;

		return sources;
	}

	bool CoopPart::host_lobby( const char* map, lobby_mode_t mode ) {
		if( m_test_lobby == test_lobby_t::off )
			return m_match_lobby.host( map, mode );

		console_print( "[p2sr] test: a lobby on %s would open now\n", map );
		return true;
	}

	bool CoopPart::join_lobby( std::uint64_t lobby ) {
		if( m_test_lobby == test_lobby_t::off )
			return m_match_lobby.join( lobby );

		console_print( "[p2sr] test: an invite would be accepted now\n" );
		return true;
	}

	bool CoopPart::show_new_lobby( ) {
		if( m_match_lobby.state( ).m_role == lobby_role_t::none )
			return false;

		m_coop_lobby.open( );
		return true;
	}

	// the host starts the session's map for both.
	bool CoopPart::start_session( ) {
		const bool new_run = begins_run( m_match_lobby.state( ) );
		const bool started = m_match_lobby.start( );
		m_client->menus( ).end_run_after( started && new_run );

		return started;
	}

	// whether this session starts the full game category again. on another map a run goes on, as it does when its
	// partner comes back.
	bool CoopPart::begins_run( const lobby_state_t& session ) const {
		const fullgame::category_t& category = m_client->run( ).m_fullgame.category( );

		return campaign_session( session ) && std::strcmp( session.m_map, category.m_first_map ) == 0;
	}

	// null without a session.
	const lobby_state_t* CoopPart::lobby_state( ) const {
		return m_match_lobby.connected( ) ? &m_match_lobby.state( ) : nullptr;
	}

	MatchLobby::sources_t CoopPart::match_sources( ) const {
		MatchLobby::sources_t sources{ };
		sources.m_context = m_client;
		sources.m_events  = &m_client->events( );
		sources.m_command = member_callback< &Client::run_command >;

		// what the screen hears.
		sources.m_changed      = coop_callback< &CoopPart::session_changed >;
		sources.m_disconnected = coop_callback< &CoopPart::partner_gone >;
		sources.m_coop         = engine_callback< &EngineBridge::search_paths, &SearchPaths::set_coop_session >;

		// found out on the game thread: the row goes off, and p2sr_status says why.
		sources.m_failed = &Client::row_failed< feature_t::coop_lobby >;

		return sources;
	}

	// the lobby follows the session, but stays quiet while the loading screen hides a host swap.
	void CoopPart::session_changed( ) {
		if( !m_host_swap.hidden( ) )
			m_coop_lobby.changed( );
	}

	// takes the player back to the lobby, unless a host swap moves both players itself.
	void CoopPart::partner_gone( disconnect_reason_t reason, const lobby_state_t& before ) {
		const bool swapping = m_host_swap.phase( ) != coop::swap_phase_t::idle;

		m_coop_lobby.disconnected( reason, before, swapping );
	}

	// -- the host swap --

	// both players agree in the pause menu. the guest then hosts a new session and invites the
	// host, who closes the old one and accepts, and the map starts again (coop/host_swap.h).
	void CoopPart::install_host_swap( ) {
		const bool lobby = m_client->feature_available( feature_t::coop_lobby );
		const bool link  = m_client->feature_available( feature_t::coop_link );

		// the players agree over the link, and the lobby makes the new session.
		if( lobby && link ) {
			m_host_swap.set_actions( swap_actions( ) );
			m_coop_link.set_swap_listener( coop_callback< &CoopPart::m_host_swap, &coop::HostSwap::receive >,
			                               m_client );
		}

		// it moves on frame by frame. without the lobby or the link it still sees where the player is, for its entry.
		const bool installed =
		    m_client->events( ).add_listener< frame_event_t >( coop_callback< &CoopPart::host_swap_frame >, m_client );

		m_client->require( installed, "the coop host swap isn't offered: no room for its frame listener" );
	}

	coop::swap_actions_t CoopPart::swap_actions( ) const {
		coop::swap_actions_t actions{ };
		actions.m_context = m_client;

		// talk to the partner.
		actions.m_send = link_callback< &coop::Link::send_swap >;
		actions.m_post = link_callback< &coop::Link::post_swap >;
		actions.m_read = link_callback< &coop::Link::partner_swap >;

		// leave the old session. a host's fullgame run ends as a reset; an attempt ends with its level.
		actions.m_end_run    = member_callback< &Client::run, &RunPart::m_fullgame, &fullgame::Timer::reset_run >;
		actions.m_leave      = lobby_callback< &MatchLobby::leave >;
		actions.m_disconnect = member_callback< &Client::menus, &MenusPart::leave_map >;

		// meet in the new one.
		actions.m_steam_id = coop_callback< &CoopPart::own_steam_id >;
		actions.m_host     = lobby_callback< &MatchLobby::host >;
		actions.m_invite   = lobby_callback< &MatchLobby::invite >;
		actions.m_join     = lobby_callback< &MatchLobby::join >;
		actions.m_invites  = lobby_callback< &MatchLobby::invites >;
		actions.m_start    = coop_callback< &CoopPart::start_session >;

		// what the player sees: the loading screen, and the rest only when something goes wrong.
		actions.m_cover   = coop_callback< &CoopPart::cover_swap >;
		actions.m_uncover = coop_callback< &CoopPart::uncover_swap >;
		actions.m_notice  = &show_toast< toast_t::info >;
		actions.m_hosting = coop_callback< &CoopPart::open_new_lobby >;

		return actions;
	}

	std::uint64_t CoopPart::own_steam_id( ) const {
		const EngineBridge& engine  = m_client->game( ).m_engine;
		const std::uint64_t account = engine.steam_account_id( );

		// without the Steam API, the engine's own idea of the local player.
		return account ? account : engine.local_steam_id( );
	}

	// where the new host sees a swap that didn't go by itself.
	void CoopPart::open_new_lobby( ) {
		m_coop_lobby.open( );
	}

	// the loading screen from the old map to the new one. the main menu would open under it and take its clicks.
	bool CoopPart::cover_swap( const char* map, std::int32_t step ) {
		// the bar's share of a step. the rest is the map's own load.
		constexpr std::int32_t step_percent{ 8 };

		const std::int32_t percent = step * step_percent;
		if( !m_client->loading( ).m_loading.hold( map, percent, percent + step_percent ) )
			return false;

		m_client->menus( ).m_menu.set_enabled( false );
		return true;
	}

	void CoopPart::uncover_swap( ) {
		m_client->loading( ).m_loading.release( );
		m_client->menus( ).m_menu.set_enabled( m_client->feature_active( feature_t::main_menu ) );

		// the lobby has missed the new session. who joined it is no news by now.
		m_coop_lobby.changed( false );
	}

	// what the swap sees of the game each frame: a few fields, no allocation.
	void CoopPart::host_swap_frame( const frame_event_t& event ) {
		const EngineBridge& engine = m_client->game( ).m_engine;
		const game_state_t& state  = *event.m_state;
		const bool          host   = state.m_coop_role == coop_role_t::host;

		coop::swap_frame_t frame{ };

		// the players, and whether their clients can talk.
		frame.m_role            = state.m_coop_role;
		frame.m_partner         = engine.coop_partner( );
		frame.m_protocol        = engine.coop_partner_protocol( );
		frame.m_linked          = m_client->feature_active( feature_t::coop_link );
		frame.m_partner_present = host && state.m_partner.m_known;

		// where this game is.
		frame.m_at_menu    = !state.m_map[ 0 ] && !state.m_loading;
		frame.m_map        = state.m_map;
		frame.m_lobby      = lobby_state( );
		frame.m_frame_time = event.m_frame_time;

		m_host_swap.frame( frame );
	}

	// -- the chat --

	// the client's feed and box take the place of the game's. the feed is a HUD element, so
	// the game's own chat stays while the HUD row is off, or when the takeover can't hook.
	void CoopPart::install_chat( ) {
		m_client->require_ui( feature_t::chat_takeover, chat::Chat::document,
		                      []( Client& client ) { return client.coop( ).start_chat( ); } );
	}

	bool CoopPart::start_chat( ) {
		// the feed and the box.
		chat::chat_sources_t chat{ };
		chat.m_context      = m_client;
		chat.m_ui           = &m_client->ui( );
		chat.m_events       = &m_client->events( );
		chat.m_config       = &m_client->config( );
		chat.m_run          = member_callback< &Client::run_command >;
		chat.m_filter_flags = coop_callback< &CoopPart::chat_filter_flags >;
		chat.m_hud          = coop_callback< &CoopPart::hud_on >;

		if( !m_chat.install( chat ) )
			return false;

		// the takeover gives it the game's chat lines, and the say and say_team binds.
		ChatTakeover::sources_t takeover{ };
		takeover.m_context = m_client;
		takeover.m_events  = &m_client->events( );
		takeover.m_line    = coop_callback< &CoopPart::m_chat, &chat::Chat::receive >;
		takeover.m_open    = coop_callback< &CoopPart::m_chat, &chat::Chat::open >;
		takeover.m_failed  = &Client::row_failed< feature_t::chat_takeover >;

		return m_chat_takeover.install( takeover );
	}

	// the player's cl_chatfilters, or the game's default while it can't be read.
	std::int32_t CoopPart::chat_filter_flags( ) const {
		const char*  value = m_client->game( ).m_engine.console_variable( "cl_chatfilters" );
		std::int32_t flags{ };

		return value && parse_whole( value, flags ) ? flags : chat::default_filter_flags;
	}

	bool CoopPart::hud_on( ) const {
		return m_client->feature_active( feature_t::hud );
	}
}

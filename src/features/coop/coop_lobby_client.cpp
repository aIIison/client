#include "coop_lobby_screen.h"

#include "bridge/engine_bridge.h"
#include "client.h"
#include "client_callbacks.h"
#include "community_coop_hold.h"
#include "coop/lost_partner.h"
#include "coop_link.h"
#include "fullgame/fullgame.h"
#include "game_display.h"
#include "host_swap.h"
#include "lobby_gate.h"
#include "match_lobby.h"
#include "menus/game_menu.h"
#include "run/preflight_screen.h"
#include "run/restart.h"
#include "test_session.h"
#include "workshop/item_query.h"
#include "workshop/local_maps.h"
#include "workshop/map_download.h"
#include "workshop/workshop_screen.h"

#include <cstring>

// what the coop lobby asks of the client: the match session behind it, the friends, and a workshop map.
namespace p2sr::coop_lobby {
	// the browser's coop Play and Practice open it, and so does a session joined from the
	// Steam overlay. where it can't work, the row is unavailable and the stock flow stays.
	void CoopLobbyScreen::install( ) {
		std::string problem = get< GameDisplay >( ).ui_problem( document );

		if( problem.empty( ) && !install( client_sources( ) ) )
			problem = "the UI refused its document or data";

		if( !problem.empty( ) ) {
			fail( problem );
			return;
		}

		// a host's progress reset is the guest's too.
		if( coop::Link& link = get< coop::Link >( ); link.works( ) )
			link.set_reset_listener( member_callback< &CoopLobbyScreen::reset_by_host >, this );
	}

	CoopLobbyScreen::sources_t CoopLobbyScreen::client_sources( ) const {
		coop_lobby_actions_t actions{ };
		actions.m_context = &client( );

		// the session.
		actions.m_state    = component_callback< &CoopLobbyScreen::game_session >;
		actions.m_host     = component_callback< &LobbyGate::host >;
		actions.m_start    = component_callback< &CoopLobbyScreen::start_session >;
		actions.m_join     = component_callback< &LobbyGate::join >;
		actions.m_leave    = component_callback< &CoopLobbyScreen::leave_session >;
		actions.m_set_mode = member_callback< &Client::set_mode >;

		// the friends to invite.
		actions.m_friends        = component_callback< &MatchLobby::friends >;
		actions.m_avatar         = component_callback< &MatchLobby::avatar >;
		actions.m_invite         = component_callback< &MatchLobby::invite >;
		actions.m_invites        = component_callback< &MatchLobby::invites >;
		actions.m_invite_overlay = component_callback< &MatchLobby::invite_overlay >;

		// the progress reset, through the game's own commands.
		actions.m_command     = member_callback< &Client::run_command >;
		actions.m_leave_map   = component_callback< &menu::GameMenu::leave_map >;
		actions.m_restart_run = component_callback< &CoopLobbyScreen::restart_run >;
		actions.m_in_run      = component_callback< &CoopLobbyScreen::in_run >;
		actions.m_own_run     = component_callback< &CoopLobbyScreen::own_run >;
		actions.m_set_global  = engine_callback< &EngineBridge::set_server_global >;
		actions.m_partner     = engine_callback< &EngineBridge::coop_partner >;
		actions.m_progress    = component_callback< &CoopLobbyScreen::saved_progress >;

		actions.m_workshop = workshop_actions( );

		// and a partner on the client resets with it.
		if( get< coop::Link >( ).works( ) ) {
			actions.m_send_reset      = component_callback< &coop::Link::send_reset >;
			actions.m_reset_confirmed = component_callback< &coop::Link::reset_confirmed >;
		}

		sources_t sources{ };
		sources.m_ui      = &ui( );
		sources.m_events  = &events( );
		sources.m_state   = &client( ).game_state( );
		sources.m_config  = &config( );
		sources.m_actions = actions;

		return sources;
	}

	workshop_actions_t CoopLobbyScreen::workshop_actions( ) const {
		workshop_actions_t actions{ };
		actions.m_context = &client( );
		actions.m_usable  = component_callback< &CommunityCoopHold::holding >;

		// the map on this PC.
		actions.m_file  = component_callback< &workshop::LocalMaps::file_now >;
		actions.m_known = component_callback< &workshop::LocalMaps::about >;
		actions.m_solo  = component_callback< &CoopLobbyScreen::play_workshop_solo >;

		// the map on the Workshop.
		actions.m_ask           = component_callback< &workshop::ItemQuery::ask >;
		actions.m_answer        = component_callback< &CoopLobbyScreen::workshop_answer >;
		actions.m_download      = component_callback< &workshop::MapDownload::start >;
		actions.m_cancel        = component_callback< &workshop::MapDownload::cancel >;
		actions.m_read_download = component_callback< &workshop::MapDownload::read >;

		// the partner.
		actions.m_offer         = component_callback< &MatchLobby::offer_map >;
		actions.m_send_progress = component_callback< &MatchLobby::send_progress >;
		actions.m_send_ready    = component_callback< &MatchLobby::send_ready >;

		return actions;
	}

	const workshop::item_t* CoopLobbyScreen::workshop_answer( float seconds ) {
		workshop::ItemQuery& steam = get< workshop::ItemQuery >( );

		steam.tick( seconds );
		return steam.answer( );
	}

	bool CoopLobbyScreen::play_workshop_solo( const char* map ) {
		return get< preflight::PreflightScreen >( )
		    .start_checked( component_callback< &workshop::WorkshopScreen::start_map >, map );
	}

	// -- the match session --

	const lobby_state_t* CoopLobbyScreen::game_session( ) const {
		if( const TestSession& test = get< TestSession >( ); test.on( ) )
			return &test.state( );

		const MatchLobby& match = get< MatchLobby >( );

		return match.connected( ) ? &match.state( ) : nullptr;
	}

	bool CoopLobbyScreen::start_session( ) {
		TestSession&         test    = get< TestSession >( );
		const lobby_state_t* session = game_session( );

		const bool new_run = session && begins_run( *session );
		const bool started = test.on( ) ? test.start( ) : get< MatchLobby >( ).start( );
		get< fullgame::Timer >( ).end_run_after( started && new_run );

		return started;
	}

	bool CoopLobbyScreen::leave_session( ) {
		TestSession& test = get< TestSession >( );

		return test.on( ) ? test.leave( ) : get< MatchLobby >( ).leave( );
	}

	bool CoopLobbyScreen::begins_run( const lobby_state_t& session ) const {
		const fullgame::category_t& category = get< fullgame::Timer >( ).category( );

		return campaign_session( session ) && std::strcmp( session.m_map, category.m_first_map ) == 0;
	}

	// only on the map that run starts on: a restart from any other would take both players there.
	bool CoopLobbyScreen::restart_run( ) {
		restart::Restart&           restart = get< restart::Restart >( );
		const restart::reset_plan_t plan    = restart.plan( );
		const char* const           map     = client( ).game_state( ).m_map;

		if( plan.m_kind != restart::reset_kind_t::coop_map || std::strcmp( plan.m_target, map ) != 0 )
			return false;

		return m_reset_at_load ? restart.reset_before_start( ) : restart.request( );
	}

	bool CoopLobbyScreen::in_run( ) const {
		return get< fullgame::Timer >( ).state( ) == timer::timer_state_t::running;
	}

	// a guest's run is its host's, and a run of another kind may wait for its own maps meanwhile.
	lobby_run_t CoopLobbyScreen::own_run( ) const {
		const fullgame::Timer&      timer    = get< fullgame::Timer >( );
		const fullgame::category_t& category = timer.category( );

		if( !in_run( ) || timer.following( ) || category.m_session != fullgame::session_t::coop )
			return { };

		return { timer.last_map( ), category.m_first_map, category.m_name };
	}

	void CoopLobbyScreen::session_changed( ) {
		const lobby_state_t* const session = game_session( );
		get< LostPartner >( ).session_changed( session && session->m_partner );

		// the loading screen hides a host swap, and nothing else may show then.
		if( !get< coop::HostSwap >( ).hidden( ) )
			changed( );
	}

	// takes the player back to the lobby, unless a host swap moves both players itself.
	void CoopLobbyScreen::partner_gone( disconnect_reason_t reason, const lobby_state_t& before ) {
		const bool         swapping = get< coop::HostSwap >( ).phase( ) != coop::swap_phase_t::idle;
		const TestSession& test     = get< TestSession >( );

		disconnected( reason, test.on( ) ? test.state( ) : before, swapping );
	}

	void CoopLobbyScreen::session_failed( const char* why ) {
		client( ).feature_failed( which( ), why );
	}

	coop_progress_t CoopLobbyScreen::saved_progress( ) const {
		if( const TestSession& test = get< TestSession >( ); test.on( ) )
			return test.progress( );

		const std::int32_t complete = get< MatchLobby >( ).maps_complete( );

		// the game couldn't say.
		if( complete < 0 )
			return coop_progress_t::unknown;

		return complete ? coop_progress_t::kept : coop_progress_t::cleared;
	}
}

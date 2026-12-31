#include "pause_screen.h"

#include "challenge_mode/cm_screen.h"
#include "client.h"
#include "client_callbacks.h"
#include "coop/coop_lobby_screen.h"
#include "coop/host_swap.h"
#include "game_display.h"
#include "game_menu.h"
#include "hud/hud_editor.h"
#include "pause_takeover.h"
#include "practice/practice_screen.h"
#include "recorded_partner/recorded_partner.h"
#include "run/attempts.h"
#include "run/instant_restart.h"
#include "run/map_start.h"
#include "run/preflight_screen.h"
#include "run/restart.h"
#include "run/run_mode.h"
#include "settings/open_settings.h"
#include "settings/session_panel.h"
#include "takeover/takeover.h"
#include "workshop/local_maps.h"
#include "workshop/workshop_screen.h"

#include <string>

// what the pause menu asks of the client: what its entries do, and the screens they open.
namespace p2sr::pause {

	// Esc in a level opens it in place of the game's own, once the game paused the stock way
	// (frontend/pause_takeover.h).
	void PauseScreen::install( ) {
		std::string problem = get< GameDisplay >( ).ui_problem( document );

		if( problem.empty( ) && !install( client_sources( ) ) )
			problem = "the UI refused its document or data";

		if( !problem.empty( ) )
			fail( problem );
	}

	PauseScreen::sources_t PauseScreen::client_sources( ) const {
		sources_t sources{ };

		// what the menu works with.
		sources.m_ui       = &ui( );
		sources.m_events   = &events( );
		sources.m_state    = &client( ).game_state( );
		sources.m_actions  = client_actions( );
		sources.m_store    = &store( );
		sources.m_config   = &config( );
		sources.m_attempts = &get< attempts::SessionStats >( );

		// Select chamber's panel is the challenge mode browser's, with its actions.
		sources.m_chamber_actions = get< cm::CmScreen >( ).actions( );
		sources.m_invite_card     = &get< coop_lobby::CoopLobbyScreen >( ).invite_card( );

		return sources;
	}

	pause_actions_t PauseScreen::client_actions( ) const {
		pause_actions_t actions{ };
		actions.m_context = &client( );

		// the menu's entries.
		actions.m_resume       = component_callback< &menu::GameMenu::resume_game >;
		actions.m_restart      = component_callback< &PauseScreen::restart_level >;
		actions.m_instant      = component_callback< &instant_restart::InstantRestart::restarts_here >;
		actions.m_restart_plan = component_callback< &restart::Restart::plan >;
		actions.m_settings     = component_callback< &settings::OpenSettings::open >;
		actions.m_hud_layout   = component_callback< &hud::HudEditor::edit_layout >;
		actions.m_exit         = component_callback< &menu::GameMenu::leave_map >;
		actions.m_quit         = component_callback< &menu::GameMenu::quit_game >;

		// what the menu follows. leaving a run whose timer goes asks first.
		actions.m_set_mode  = member_callback< &Client::set_mode >;
		actions.m_paused    = component_callback< &PauseTakeover::game_ui_visible >;
		actions.m_run_going = component_callback< &PauseScreen::leaves_run >;

		// Select chamber.
		actions.m_load_chamber = component_callback< &PauseScreen::load_in_session >;
		actions.m_picker       = component_callback< &PauseScreen::picker_name >;
		actions.m_open_picker  = component_callback< &PauseScreen::open_picker_screen >;

		// Swap host shows in online coop, greyed with why while it can't act.
		actions.m_swap_view = component_callback< &coop::HostSwap::view >;
		actions.m_swap      = component_callback< &coop::HostSwap::act >;

		// Go to hub.
		actions.m_go_to_hub = component_callback< &PauseScreen::go_to_hub >;
		actions.m_progress  = component_callback< &coop_lobby::CoopLobbyScreen::saved_progress >;

		// the menu makes room for the Session settings panel. a click beside the panel acts there and closes it.
		actions.m_session_settings = component_callback< &settings::SessionPanel::open >;
		actions.m_panel_showing    = component_callback< &settings::SessionPanel::showing >;
		actions.m_clicked          = component_callback< &settings::SessionPanel::clicked_outside >;

		actions.m_names = get< workshop::LocalMaps >( ).names( );

		return actions;
	}

	// -- what the entries do --

	bool PauseScreen::restart_level( ) {
		// the level's own start, also during a takeover: only the Restart key goes back to its point.
		get< takeover::Takeover >( ).stop( );

		return get< restart::Restart >( ).request_checked( restart::restart_t::resume_and_reload );
	}

	bool PauseScreen::leaves_run( ) const {
		return get< run_mode::RunMode >( ).in_run_mode( ) && get< run_mode::RunMode >( ).timer_running( );
	}

	// Select chamber stays in the session and the mode: in coop the changelevel takes the partner along.
	bool PauseScreen::load_in_session( const char* map ) {
		if( !client( ).game_state( ).m_challenge_mode )
			return load_picked( map, nullptr );

		// in challenge mode it is a new attempt.
		return get< preflight::PreflightScreen >( ).start_checked( component_callback< &PauseScreen::load_picked >, map );
	}

	bool PauseScreen::load_picked( const char* map, const char* ) {
		// the game has to run again before it can change the map.
		if( !get< menu::GameMenu >( ).resume_game( ) )
			return false;

		// a takeover's run is the old chamber's. a recorded partner comes along by itself.
		get< takeover::Takeover >( ).stop( );

		return get< map_start::MapStart >( ).start_map( map, client( ).game_state( ).m_challenge_mode );
	}

	// the game's own command: the host's server takes it from either player and moves both (docs/re/coop.md, "The pause
	// menu's Go to hub").
	bool PauseScreen::go_to_hub( ) {
		// the game has to run again before it can change the map.
		if( !get< menu::GameMenu >( ).resume_game( ) )
			return false;

		// a takeover's run is the old map's.
		get< takeover::Takeover >( ).stop( );

		return client( ).run_command( "go_to_hub" );
	}

	picker_t PauseScreen::session_picker( ) const {
		// a full run's partner goes from level to level by itself.
		const bool full_run = get< recorded_partner::RecordedPartner >( ).full_run( );
		const bool practice = client( ).mode( ) == run_mode_t::practice && !full_run;

		return picker_for( client( ).game_state( ), practice );
	}

	const char* PauseScreen::picker_name( ) const {
		switch( session_picker( ) ) {
		case picker_t::workshop:
			return get< workshop::WorkshopScreen >( ).available( ) ? "Workshop page" : nullptr;
		case picker_t::practice:
			return get< practice::PracticeScreen >( ).can_open( ) ? "Practice screen" : nullptr;
		default:
			return nullptr;
		}
	}

	bool PauseScreen::open_picker_screen( ) {
		if( session_picker( ) == picker_t::practice ) {
			const game_state_t& state   = client( ).game_state( );
			const bool          partner = get< recorded_partner::RecordedPartner >( ).session( );

			return get< practice::PracticeScreen >( ).open_over_map( state.m_map, state.m_challenge_mode, partner );
		}

		return get< workshop::WorkshopScreen >( ).open_over_map( );
	}
}

#include "pause_screen.h"

#include "challenge_mode/cm_screen.h"
#include "client.h"
#include "client/coop_part.h"
#include "client/game_part.h"
#include "client/hud_part.h"
#include "client/menus_part.h"
#include "client/part_callbacks.h"
#include "client/run_part.h"
#include "pause_takeover.h"
#include "practice/practice_screen.h"
#include "run/instant_restart.h"
#include "run/preflight_screen.h"
#include "run/restart.h"
#include "settings/open_settings.h"
#include "settings/session_panel.h"
#include "takeover/takeover.h"
#include "workshop/local_maps.h"
#include "workshop/workshop_screen.h"

#include <string>

// what the pause menu asks of the client: what its entries do, and the screens they open.
namespace p2sr::pause {
	namespace {
		template < auto function >
		constexpr auto host_swap_callback = member_callback< &Client::coop, &CoopPart::m_host_swap, function >;
	}

	// Esc in a level opens it in place of the game's own, once the game paused the stock way
	// (frontend/pause_takeover.h).
	void PauseScreen::install( ) {
		std::string problem = client( ).game( ).ui_problem( document );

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
		sources.m_attempts = &client( ).run( ).m_attempts;

		// Select chamber's panel is the challenge mode browser's, with its actions.
		sources.m_chamber_actions = get< cm::CmScreen >( ).actions( );
		sources.m_invite_card     = &client( ).coop( ).m_coop_lobby.invite_card( );

		return sources;
	}

	pause_actions_t PauseScreen::client_actions( ) const {
		pause_actions_t actions{ };
		actions.m_context = &client( );

		// the menu's entries.
		actions.m_resume       = menus_callback< &MenusPart::resume_game >;
		actions.m_restart      = component_callback< &PauseScreen::restart_level >;
		actions.m_instant      = component_callback< &instant_restart::InstantRestart::restarts_here >;
		actions.m_restart_plan = component_callback< &restart::Restart::plan >;
		actions.m_settings     = component_callback< &settings::OpenSettings::open >;
		actions.m_hud_layout   = member_callback< &Client::hud, &HudPart::open_hud_editor >;
		actions.m_exit         = menus_callback< &MenusPart::leave_map >;
		actions.m_quit         = menus_callback< &MenusPart::quit_game >;

		// what the menu follows. leaving a run whose timer goes asks first.
		actions.m_set_mode  = member_callback< &Client::set_mode >;
		actions.m_paused    = component_callback< &PauseTakeover::game_ui_visible >;
		actions.m_run_going = component_callback< &PauseScreen::leaves_run >;

		// Select chamber.
		actions.m_load_chamber = component_callback< &PauseScreen::load_in_session >;
		actions.m_picker       = component_callback< &PauseScreen::picker_name >;
		actions.m_open_picker  = component_callback< &PauseScreen::open_picker_screen >;

		// Swap host shows in online coop, greyed with why while it can't act.
		actions.m_swap_view = host_swap_callback< &coop::HostSwap::view >;
		actions.m_swap      = host_swap_callback< &coop::HostSwap::act >;

		// Go to hub.
		actions.m_go_to_hub = component_callback< &PauseScreen::go_to_hub >;
		actions.m_progress  = coop_callback< &CoopPart::coop_progress >;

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

		return client( ).run( ).request_restart( RunPart::restart_t::resume_and_reload );
	}

	bool PauseScreen::leaves_run( ) const {
		return client( ).menus( ).in_run_mode( ) && client( ).run( ).timer_running( );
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
		if( !client( ).menus( ).resume_game( ) )
			return false;

		// a takeover's run is the old chamber's. a recorded partner comes along by itself.
		get< takeover::Takeover >( ).stop( );

		return client( ).run( ).start_map( map, client( ).game_state( ).m_challenge_mode );
	}

	// the game's own command: the host's server takes it from either player and moves both (docs/re/coop.md, "The pause
	// menu's Go to hub").
	bool PauseScreen::go_to_hub( ) {
		// the game has to run again before it can change the map.
		if( !client( ).menus( ).resume_game( ) )
			return false;

		// a takeover's run is the old map's.
		get< takeover::Takeover >( ).stop( );

		return client( ).run_command( "go_to_hub" );
	}

	picker_t PauseScreen::session_picker( ) const {
		// a full run's partner goes from level to level by itself.
		const recorded_partner::RecordedPartner& partner = client( ).coop( ).m_recorded_partner;
		const bool                               chosen  = partner.session( ) && !partner.full_run( );

		return picker_for( client( ).game_state( ), chosen );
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
		if( session_picker( ) == picker_t::practice )
			return get< practice::PracticeScreen >( ).open_over_map( client( ).game_state( ).m_map );

		return get< workshop::WorkshopScreen >( ).open_over_map( );
	}
}

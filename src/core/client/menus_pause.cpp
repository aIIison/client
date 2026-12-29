#include "menus_part.h"

#include "cm_maps.h"
#include "coop_part.h"
#include "feature_table.h"
#include "game_state.h"
#include "hud_part.h"
#include "loading_part.h"
#include "part_callbacks.h"
#include "run/instant_restart.h"
#include "run/restart.h"
#include "run_part.h"
#include "settings_part.h"
#include "takeover/takeover.h"
#include "text.h"
#include "tools_part.h"
#include "viewsnaps/viewsnaps.h"

// the pause menu: what its entries do, the Session settings panel over it, and how Esc opens it.
namespace p2sr {

	namespace {
		template < auto function >
		constexpr auto host_swap_callback = member_callback< &Client::coop, &CoopPart::m_host_swap, function >;

		template < auto function >
		constexpr auto session_panel_callback = menus_callback< &MenusPart::m_session_panel, function >;
	}

	// Esc in a level opens it in place of the game's own, once the game paused the stock way
	// (frontend/pause_takeover.h).
	void MenusPart::install_pause( ) {
		m_client->require_ui( feature_t::pause_menu, pause::PauseScreen::document,
		                      []( Client& client ) { return client.menus( ).start_pause( ); } );
	}

	bool MenusPart::start_pause( ) {
		const pause::PauseScreen::sources_t sources = pause_sources( );

		return start_session_panel( ) && m_pause.install( sources ) && start_pause_takeover( );
	}

	pause::PauseScreen::sources_t MenusPart::pause_sources( ) {
		pause::PauseScreen::sources_t sources{ };

		// what the menu works with.
		sources.m_ui       = &m_client->ui( );
		sources.m_events   = &m_client->events( );
		sources.m_state    = &m_client->game_state( );
		sources.m_actions  = pause_actions( );
		sources.m_store    = &m_client->store( );
		sources.m_config   = &m_client->config( );
		sources.m_attempts = &m_client->run( ).m_attempts;

		// Select chamber's panel is the challenge mode browser's, with its actions.
		sources.m_chamber_actions = m_cm.actions( );
		sources.m_invite_card     = &m_client->coop( ).m_coop_lobby.invite_card( );

		return sources;
	}

	pause::pause_actions_t MenusPart::pause_actions( ) const {
		pause::pause_actions_t actions{ };
		actions.m_context = m_client;

		// the menu's entries.
		actions.m_resume       = menus_callback< &MenusPart::resume_game >;
		actions.m_restart      = menus_callback< &MenusPart::restart_from_pause >;
		actions.m_instant      = component_callback< &instant_restart::InstantRestart::restarts_here >;
		actions.m_restart_plan = component_callback< &restart::Restart::plan >;
		actions.m_settings     = menus_callback< &MenusPart::open_settings >;
		actions.m_hud_layout   = member_callback< &Client::hud, &HudPart::open_hud_editor >;
		actions.m_exit         = menus_callback< &MenusPart::leave_map >;
		actions.m_quit         = menus_callback< &MenusPart::quit_game >;

		// what the menu follows. leaving a run whose timer goes asks first.
		actions.m_set_mode  = member_callback< &Client::set_mode >;
		actions.m_paused    = menus_callback< &MenusPart::m_pause_takeover, &PauseTakeover::game_ui_visible >;
		actions.m_run_going = menus_callback< &MenusPart::run_going >;

		// Select chamber.
		actions.m_load_chamber = menus_callback< &MenusPart::load_chamber >;
		actions.m_picker       = menus_callback< &MenusPart::picker >;
		actions.m_open_picker  = menus_callback< &MenusPart::open_picker >;

		// Swap host shows in online coop, greyed with why while it can't act.
		actions.m_swap_view = host_swap_callback< &coop::HostSwap::view >;
		actions.m_swap      = host_swap_callback< &coop::HostSwap::act >;

		// Go to hub.
		actions.m_go_to_hub = menus_callback< &MenusPart::go_to_hub >;
		actions.m_progress  = coop_callback< &CoopPart::coop_progress >;

		// the menu makes room for the Session settings panel. a click beside the panel acts there and closes it.
		actions.m_session_settings = session_panel_callback< &settings::SessionPanel::open >;
		actions.m_panel_showing    = session_panel_callback< &settings::SessionPanel::showing >;
		actions.m_clicked          = session_panel_callback< &settings::SessionPanel::clicked_outside >;

		actions.m_names = workshop_names( );

		return actions;
	}

	// -- what the entries do --

	bool MenusPart::restart_from_pause( ) {
		// the level's own start, also during a takeover: only the Restart key goes back to its point.
		m_client->get< takeover::Takeover >( ).stop( );

		return m_client->run( ).request_restart( RunPart::restart_t::resume_and_reload );
	}

	bool MenusPart::run_going( ) const {
		return in_run_mode( ) && m_client->run( ).timer_running( );
	}

	// Select chamber stays in the session and the mode: in coop the changelevel takes the partner along.
	bool MenusPart::load_chamber( const char* map ) {
		if( !m_client->game_state( ).m_challenge_mode )
			return load_picked_chamber( map, nullptr );

		// in challenge mode it is a new attempt.
		return start_checked( menus_callback< &MenusPart::load_picked_chamber >, map );
	}

	bool MenusPart::load_picked_chamber( const char* map, const char* ) {
		// the game has to run again before it can change the map.
		if( !resume_game( ) )
			return false;

		// a takeover's run is the old chamber's. a recorded partner comes along by itself.
		m_client->get< takeover::Takeover >( ).stop( );

		return m_client->run( ).start_map( map, m_client->game_state( ).m_challenge_mode );
	}

	// the game's own command: the host's server takes it from either player and moves both (docs/re/coop.md, "The pause
	// menu's Go to hub").
	bool MenusPart::go_to_hub( ) {
		// the game has to run again before it can change the map.
		if( !resume_game( ) )
			return false;

		// a takeover's run is the old map's.
		m_client->get< takeover::Takeover >( ).stop( );

		return m_client->run_command( "go_to_hub" );
	}

	pause::picker_t MenusPart::picker_screen( ) const {
		// a full run's partner goes from level to level by itself.
		const recorded_partner::RecordedPartner& partner = m_client->coop( ).m_recorded_partner;
		const bool                               chosen  = partner.session( ) && !partner.full_run( );

		return pause::picker_for( m_client->game_state( ), chosen );
	}

	const char* MenusPart::picker( ) const {
		switch( picker_screen( ) ) {
		case pause::picker_t::workshop:
			return m_workshop_page.available( ) ? "Workshop page" : nullptr;
		case pause::picker_t::practice:
			return m_practice.available( ) ? "Practice screen" : nullptr;
		default:
			return nullptr;
		}
	}

	bool MenusPart::open_picker( ) {
		if( picker_screen( ) == pause::picker_t::practice )
			return m_practice.open_over_map( m_client->game_state( ).m_map );

		return m_workshop_page.open_over_map( );
	}

	// -- the Session settings panel --

	// it opens over the menu, and holds the in-play tools and the trigger editor.
	bool MenusPart::start_session_panel( ) {
		// without Settings there are no rows to show, and the menu works without the panel.
		if( !m_client->feature_available( feature_t::settings_screen ) )
			return true;

		settings::SessionPanel::sources_t sources{ };

		// what the panel works with.
		sources.m_ui       = &m_client->ui( );
		sources.m_events   = &m_client->events( );
		sources.m_settings = &m_client->settings( ).m_settings;
		sources.m_context  = m_client;

		// its two editors.
		sources.m_edit_triggers  = member_callback< &Client::tools, &ToolsPart::open_trigger_editor >;
		sources.m_edit_viewsnaps = member_callback< &Client::tools, &ToolsPart::open_viewsnap_editor >;

		// what it follows: the menu under it, the mode and where the player is.
		sources.m_active   = menus_callback< &MenusPart::m_pause, &pause::PauseScreen::showing >;
		sources.m_run_mode = menus_callback< &MenusPart::in_run_mode >;
		sources.m_practice = menus_callback< &MenusPart::switch_to_practice >;
		sources.m_where    = menus_callback< &MenusPart::read_session_where >;

		// the panel, then its tools' rows.
		return m_session_panel.install( sources ) && m_client->settings( ).add_tool_rows( );
	}

	// which of the panel's sections apply where the player is.
	void MenusPart::read_session_where( settings::session_where_t& where ) const {
		const game_state_t& state = m_client->game_state( );
		const cm_map_t*     map   = find_cm_map( state.m_map );

		// coop, a chamber a recorded partner can play, and an online game of the player's own.
		where.m_coop         = cm::coop_map( state.m_map ) || state.m_coop_role != coop_role_t::none;
		where.m_coop_chamber = map && map->m_mode == cm_mode_t::coop;
		where.m_hosting      = state.m_coop_role == coop_role_t::host && !state.m_splitscreen;
		where.m_takeover     = m_client->get< takeover::Takeover >( ).running( );

		// the map as its viewsnap route row names it.
		copy_text( where.m_map, state.m_map[ 0 ] ? m_client->get< viewsnaps::Viewsnaps >( ).map( ).c_str( ) : "" );
	}

	bool MenusPart::switch_to_practice( ) {
		m_pause.switch_mode( run_mode_t::practice, false );
		return true;
	}

	// -- how the game's pause opens the menu --

	bool MenusPart::start_pause_takeover( ) {
		PauseTakeover::sources_t takeover{ };

		takeover.m_events      = &m_client->events( );
		takeover.m_context     = m_client;
		takeover.m_open        = menus_callback< &MenusPart::open_pause >;
		takeover.m_keep_closed = menus_callback< &MenusPart::keep_pause_closed >;
		takeover.m_failed      = &Client::row_failed< feature_t::pause_menu >;

		return m_pause_takeover.install( takeover );
	}

	// the game paused and its UI is up: the client's menu opens, in a running map only.
	bool MenusPart::open_pause( ) {
		// is the menu switched on?
		if( !m_client->feature_active( feature_t::pause_menu ) )
			return false;

		// is a map running?
		const game_state_t& state = m_client->game_state( );

		if( !state.m_map[ 0 ] || state.m_loading )
			return false;

		// a load brings up the game's UI before the state says it loads. true keeps the stock menu
		// closed; the client's stays closed too, under the loading screen.
		if( m_client->loading( ).m_load_hooks.loading( ) )
			return true;

		return m_pause.open( );
	}

	// what paused the game the stock way stays the only thing over it.
	bool MenusPart::keep_pause_closed( ) const {
		const bool console_holds = m_console_takeover.activating( ) || m_console.holding_pause( );

		return panel_holds_pause( ) || console_holds;
	}

	const char* MenusPart::pause_cause( ) const {
		if( m_pause.showing( ) )
			return "the pause menu";

		if( m_console.holding_pause( ) )
			return "the console";

		if( panel_holds_pause( ) )
			return "a client panel";

		return m_pause_takeover.game_ui_visible( ) ? "the game's own menu or console" : nullptr;
	}

	bool MenusPart::panel_holds_pause( ) const {
		return m_cm_finish.holding( ) || m_workshop_finish.holding( ) || m_preflight.holding_game( );
	}
}

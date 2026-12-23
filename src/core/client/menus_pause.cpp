#include "menus_part.h"

#include "cm_maps.h"
#include "coop_part.h"
#include "feature_table.h"
#include "fixes.h"
#include "game_state.h"
#include "hud_part.h"
#include "loading_part.h"
#include "run_part.h"
#include "settings_part.h"
#include "text.h"
#include "tools_part.h"

namespace p2sr {

	namespace {
		// Select chamber, once the pre-run check lets it go.
		bool load_picked_chamber( void* context, const char* map, const char* ) {
			auto& client = *static_cast< Client* >( context );
			return client.menus( ).resume_game( ) &&
			       client.run( ).start_map( map, client.game_state( ).m_challenge_mode );
		}

		// Select chamber stays in the session and the mode: in coop start_map's
		// changelevel takes the partner along, so no new session starts and no one
		// is invited again. a chamber in challenge mode is a new attempt, which the
		// pre-run check may hold over the menu first.
		bool load_chamber( void* context, const char* map ) {
			auto& client = *static_cast< Client* >( context );
			if( !client.game_state( ).m_challenge_mode )
				return load_picked_chamber( context, map, nullptr );

			return client.menus( ).m_preflight.start( { &load_picked_chamber, context, map, nullptr } );
		}

		// a session started from the Practice screen picks its next chamber there,
		// at the one the player is in; not an online coop one, which leaving would
		// end for the partner too.
		bool practice_session( void* context ) {
			const auto&         client = *static_cast< const Client* >( context );
			const game_state_t& state  = client.game_state( );
			return client.menus( ).m_cm_finish.chamber_list( ) == cm::chamber_list_t::practice &&
			       client.mode( ) == run_mode_t::practice &&
			       ( state.m_coop_role == coop_role_t::none || state.m_splitscreen );
		}

		bool back_to_practice( void* context ) {
			auto& client = *static_cast< Client* >( context );
			char  map[ max_map_name ];
			copy_text( map, client.game_state( ).m_map );
			return client.menus( ).leave_map( ) && client.menus( ).m_practice.open_after_leaving( map );
		}

		// what the menu's entries do.
		pause::pause_actions_t pause_actions( Client& client ) {
			pause::pause_actions_t actions{ };
			actions.m_context = &client;
			actions.m_resume  = member_callback< &Client::menus, &MenusPart::resume_game >;
			actions.m_restart = []( void* context ) {
				return static_cast< Client* >( context )->run( ).request_restart( true );
			};
			actions.m_restart_plan = []( void* context ) {
				return static_cast< Client* >( context )->run( ).m_restart.plan( );
			};
			actions.m_settings = []( void* context ) {
				auto& client = *static_cast< Client* >( context );
				return client.feature_active( feature_t::settings_screen ) && client.settings( ).m_settings.open( );
			};
			actions.m_exit     = member_callback< &Client::menus, &MenusPart::leave_map >;
			actions.m_quit     = member_callback< &Client::menus, &MenusPart::quit_game >;
			actions.m_set_mode = member_callback< &Client::set_mode >;
			actions.m_paused =
			    member_callback< &Client::menus, &MenusPart::m_pause_takeover, &PauseTakeover::game_ui_visible >;
			actions.m_hud_layout = member_callback< &Client::hud, &HudPart::open_hud_editor >;

			actions.m_load_chamber = &load_chamber;

			// the coop host swap's entry: in online coop with a partner
			// who may run the client it shows, greyed with why while it can't act.
			actions.m_swap_view = member_callback< &Client::coop, &CoopPart::m_host_swap, &coop::HostSwap::view >;
			actions.m_swap      = member_callback< &Client::coop, &CoopPart::m_host_swap, &coop::HostSwap::act >;

			// leaving a run whose timer goes asks first: in Run mode,
			// a challenge mode attempt or a fullgame run.
			actions.m_run_going = []( void* context ) {
				const auto& client = *static_cast< const Client* >( context );
				return client.mode( ) == run_mode_t::run && client.run( ).timer_running( );
			};

			// the Session settings panel holds the in-play tools and the trigger editor.
			actions.m_session_settings =
			    member_callback< &Client::menus, &MenusPart::m_session_panel, &settings::SessionPanel::open >;

			// a click on the menu beside the panel acts there and closes the panel.
			actions.m_clicked = member_callback< &Client::menus, &MenusPart::m_session_panel,
			                                     &settings::SessionPanel::clicked_outside >;

			actions.m_practice_session = &practice_session;
			actions.m_back_to_practice = &back_to_practice;
			return actions;
		}

		// where the sections apply: coop, a coop chamber a recorded partner can play,
		// and hosting an online coop game.
		void session_where( void* context, settings::session_where_t& where ) {
			const game_state_t& state = static_cast< const Client* >( context )->game_state( );
			const cm_map_t*     map   = find_cm_map( state.m_map );
			where.m_coop              = cm::coop_map( state.m_map ) || state.m_coop_role != coop_role_t::none;
			where.m_coop_chamber      = map && map->m_mode == cm_mode_t::coop;
			where.m_hosting           = state.m_coop_role == coop_role_t::host && !state.m_splitscreen;
			copy_text( where.m_map, state.m_map );
		}

		// the Session settings panel over the menu, which holds the trigger editor too.
		bool start_session_panel( Client& client ) {
			if( !client.feature_available( feature_t::settings_screen ) )
				return true;

			settings::SessionPanel::sources_t panel{ &client.ui( ), &client.events( ), &client.settings( ).m_settings,
			                                         &client };
			panel.m_edit_triggers  = member_callback< &Client::tools, &ToolsPart::open_trigger_editor >;
			panel.m_edit_viewsnaps = member_callback< &Client::tools, &ToolsPart::open_viewsnap_editor >;
			panel.m_active         = []( void* context ) {
                return static_cast< const Client* >( context )->menus( ).m_pause.showing( );
			};
			panel.m_run_mode = []( void* context ) {
				return static_cast< const Client* >( context )->mode( ) == run_mode_t::run;
			};
			panel.m_practice = []( void* context ) {
				static_cast< Client* >( context )->menus( ).m_pause.switch_mode( run_mode_t::practice, false );
			};

			panel.m_where = &session_where;

			if( !client.menus( ).m_session_panel.install( panel ) || !client.settings( ).add_tool_rows( ) )
				return false;

			client.settings( ).practice_headings( );
			return true;
		}

		// opens the client's menu when the game paused.
		bool start_pause_takeover( Client& client ) {
			PauseTakeover::sources_t takeover{ };
			takeover.m_events  = &client.events( );
			takeover.m_context = &client;

			// the game's UI is up and paused; the client's menu opens only in a
			// running map. a load activates the game's UI as it starts, before
			// the frame's state says it loads: the stock menu stays closed
			// as before, and the client's doesn't open either, since the
			// loading screen fades in over a still of the game.
			takeover.m_open = []( void* context ) {
				auto&               client = *static_cast< Client* >( context );
				const game_state_t& state  = client.game_state( );
				if( !client.feature_active( feature_t::pause_menu ) || !state.m_map[ 0 ] || state.m_loading )
					return false;
				return client.loading( ).m_load_hooks.loading( ) || client.menus( ).m_pause.open( );
			};

			// the run-finished panel paused the game the stock way: it stays the only thing over it.
			// so does the pre-run check holding a restart.
			// so does the console that paused the game the stock console's way, a
			// delayed activation included.
			takeover.m_keep_closed = []( void* context ) {
				const auto& client = *static_cast< const Client* >( context );
				return client.menus( ).m_cm_finish.holding( ) || client.menus( ).m_preflight.holding_game( ) ||
				       client.menus( ).m_console_takeover.activating( ) || client.menus( ).m_console.holding_pause( );
			};

			// found out on the game thread: the row goes off, and p2sr_status says why.
			takeover.m_failed = &Client::row_failed< feature_t::pause_menu >;
			return client.menus( ).m_pause_takeover.install( takeover );
		}

		// the pause menu, its Session settings panel and the takeover that opens it.
		bool start_pause( Client& client ) {
			// Select chamber's panel is the CM browser's, with its actions.
			pause::PauseScreen::sources_t sources{ };
			sources.m_ui              = &client.ui( );
			sources.m_events          = &client.events( );
			sources.m_state           = &client.game_state( );
			sources.m_actions         = pause_actions( client );
			sources.m_store           = &client.store( );
			sources.m_config          = &client.config( );
			sources.m_attempts        = &client.run( ).m_attempts;
			sources.m_chamber_actions = client.menus( ).m_cm.actions( );
			sources.m_invite_card     = &client.coop( ).m_coop_lobby.invite_card( );

			return start_session_panel( client ) && client.menus( ).m_pause.install( sources ) &&
			       start_pause_takeover( client );
		}
	}

	// the pause menu: Esc in a level opens it instead of the game's own,
	// after the game paused the stock way (frontend/pause_takeover.h).
	// Resume is the engine's gameui_hide, the stock unpause; Restart
	// resumes, then takes the restart key's path; Select chamber resumes,
	// then loads the picked chamber in this session; Exit to menu leaves the
	// map, so the main menu shows. on an OS without the takeover's
	// signature the row just stays unavailable and the stock menu stays.
	void MenusPart::install_pause( ) {
		if( !PauseTakeover::supported( ) )
			return;

		m_client->require_ui( feature_t::pause_menu, pause::PauseScreen::document, &start_pause );
	}
}

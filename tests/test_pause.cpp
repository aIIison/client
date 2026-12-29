#include "elements/page_turn.h"
#include "events.h"
#include "frontend_interface.h"
#include "game_state.h"
#include "menus/pause_screen.h"
#include "pause_takeover.h"
#include "config.h"
#include "settings/session_panel.h"
#include "settings/settings_screen.h"
#include "screen_input.h"
#include "test_support.h"
#include "tests.h"
#include "text.h"
#include "ui.h"
#include "ui_backend.h"
#include "ui_sounds.h"
#include "ui_test_support.h"

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

#include <RmlUi/Core.h>

namespace p2sr::tests {
	namespace {
		// the header names the map and the mode; Restart only acts where the
		// restart key does: a challenge mode chamber, not as a coop guest. where it can't, it says why.
		bool test_view( ) {
			// a challenge mode chamber: Restart acts, also for a coop host.
			game_state_t state{ };
			copy_text( state.m_map, "sp_a1_intro2" );
			state.m_challenge_mode = true;
			pause::pause_view_t view{ };
			pause::build_view( state, view );
			if( !( text_is( view.m_map, "Portal Carousel" ) && text_is( view.m_detail, "Challenge mode" ) &&
			       view.m_can_restart ) )
				return false;

			state.m_coop_role = coop_role_t::host;
			pause::build_view( state, view );
			if( !view.m_can_restart )
				return false;

			state.m_coop_role = coop_role_t::guest;
			pause::build_view( state, view );
			if( !( !view.m_can_restart && text_is( view.m_restart_note, "The host restarts the chamber" ) ) )
				return false;

			// outside challenge mode it doesn't.
			state                  = { };
			state.m_challenge_mode = false;
			copy_text( state.m_map, "sp_a2_bts6" );
			pause::build_view( state, view );
			if( !( text_is( view.m_map, "Tube Ride" ) && text_is( view.m_detail, "Single player" ) &&
			       !view.m_can_restart && text_is( view.m_restart_note, "Only in a challenge mode chamber" ) ) )
				return false;

			// a demo and a workshop map have their own lines.
			state.m_demo_playback  = true;
			state.m_challenge_mode = true;
			pause::build_view( state, view );
			if( !( text_is( view.m_detail, "Demo" ) && !view.m_can_restart &&
			       text_is( view.m_restart_note, "Not while a demo plays" ) ) )
				return false;

			copy_text( state.m_map, "workshop/1234567890/my_workshop_map" );
			state.m_demo_playback  = false;
			state.m_coop_role      = coop_role_t::host;
			state.m_challenge_mode = false;
			pause::build_view( state, view );

			return text_is( view.m_map, "my_workshop_map" ) && text_is( view.m_detail, "Coop" );
		}

		// out of challenge mode Restart follows the restart key's plan: a
		// fullgame or chapter run restarts whole as "Restart run", and when
		// the key can't act the entry says why; never in a demo.
		bool test_restart_plan( ) {
			// a plan that loads a save or a map restarts the whole run.
			using restart::reset_kind_t;
			game_state_t state{ };
			copy_text( state.m_map, "sp_a2_bts6" );
			pause::pause_view_t view{ };
			pause::build_view( state, view );
			pause::apply_restart_plan( state, { reset_kind_t::load_save, "vault", nullptr }, view );
			if( !( view.m_can_restart && view.m_restart_run &&
			       text_is( view.m_restart_note, "The whole run again from its start" ) ) )
				return false;

			pause::build_view( state, view );
			pause::apply_restart_plan( state, { reset_kind_t::start_map, "sp_a1_intro1", nullptr }, view );
			if( !( view.m_can_restart && view.m_restart_run ) )
				return false;

			pause::build_view( state, view );
			pause::apply_restart_plan(
			    state,
			    { reset_kind_t::unavailable, nullptr, "[p2sr] restart: the host resets the run for both of you" },
			    view );
			if( !( !view.m_can_restart && !view.m_restart_run &&
			       text_is( view.m_restart_note, "The host resets the run for both of you" ) ) )
				return false;

			// a coop guest's: the host restarts the run, or the level.
			state.m_coop_role = coop_role_t::guest;
			pause::build_view( state, view );
			pause::apply_restart_plan( state, { reset_kind_t::host_run, nullptr, nullptr }, view );
			if( !( view.m_can_restart && view.m_restart_run ) )
				return false;

			state.m_challenge_mode = true;
			pause::build_view( state, view );
			pause::apply_restart_plan( state, { reset_kind_t::host_level, "mp_restart_level", nullptr }, view );
			if( !( view.m_can_restart && !view.m_restart_run &&
			       text_is( view.m_restart_note, "A new attempt, like the restart key" ) ) )
				return false;

			state.m_coop_role = coop_role_t::none;

			pause::build_view( state, view );
			pause::apply_restart_plan( state, { reset_kind_t::chamber, "restart_level", nullptr }, view );
			if( !( view.m_can_restart && !view.m_restart_run &&
			       text_is( view.m_restart_note, "A new attempt, like the restart key" ) ) )
				return false;

			// the restart key is instant, this entry isn't.
			pause::apply_restart_plan( state, { reset_kind_t::chamber, "restart_level", nullptr }, view, true );
			if( !( view.m_can_restart &&
			       text_is( view.m_restart_note, "Loads the level again; the restart key is instant" ) ) )
				return false;

			state.m_demo_playback = true;
			pause::build_view( state, view );
			pause::apply_restart_plan( state, { reset_kind_t::chamber, "restart_level", nullptr }, view );

			return !view.m_can_restart && text_is( view.m_restart_note, "Not while a demo plays" );
		}

		// what the menu's actions did, in order, and whether the game's UI is up.
		struct log_t {
			std::string m_log;
			bool        m_paused{ true };
			bool        m_settings{ true };

			// the chamber panel's side: its board's answers and the ghost row.
			std::uint32_t m_board_revision{ };
			int           m_ghost{ };

			// the host swap's entry as the client would give it.
			coop::swap_view_t m_swap{ };

			// a run's timer is going in Run mode.
			bool m_run{ };

			// the map is one of the Workshop page's.
			bool m_workshop{ };

			// what the restart key would do, set before start( ); null: Restart goes by the map alone.
			const restart::reset_plan_t* m_plan{ };

			// the Session settings panel beside the menu.
			settings::SessionPanel* m_panel{ };
		};

		bool log_action( void* context, const char* name ) {
			static_cast< log_t* >( context )->m_log += std::string( name ) + ";";
			return true;
		}

		bool resume_action( void* context ) {
			return log_action( context, "resume" );
		}

		bool restart_action( void* context ) {
			return log_action( context, "restart" );
		}

		restart::reset_plan_t restart_plan_answer( void* context ) {
			return *static_cast< const log_t* >( context )->m_plan;
		}

		bool settings_action( void* context ) {
			return static_cast< log_t* >( context )->m_settings && log_action( context, "settings" );
		}

		bool exit_action( void* context ) {
			return log_action( context, "exit" );
		}

		void quit_action( void* context ) {
			log_action( context, "quit" );
		}

		void set_mode_action( void* context, run_mode_t mode ) {
			log_action( context, mode == run_mode_t::practice ? "practice" : "run" );
		}

		bool paused_answer( void* context ) {
			return static_cast< const log_t* >( context )->m_paused;
		}

		bool load_chamber_action( void* context, const char* map ) {
			return log_action( context, ( std::string( "load " ) + map ).c_str( ) );
		}

		void swap_view_answer( void* context, coop::swap_view_t& view ) {
			view = static_cast< const log_t* >( context )->m_swap;
		}

		bool swap_action( void* context ) {
			return log_action( context, "swap" );
		}

		bool run_going_answer( void* context ) {
			return static_cast< const log_t* >( context )->m_run;
		}

		bool session_settings_action( void* context ) {
			return log_action( context, "session" );
		}

		const char* picker_answer( void* context ) {
			return static_cast< const log_t* >( context )->m_workshop ? "Workshop page" : nullptr;
		}

		bool open_picker_action( void* context ) {
			return log_action( context, "page" );
		}

		void clicked_action( void* context ) {
			if( settings::SessionPanel* panel = static_cast< log_t* >( context )->m_panel )
				panel->clicked_outside( );
		}

		bool panel_showing_answer( void* context ) {
			const settings::SessionPanel* panel = static_cast< const log_t* >( context )->m_panel;
			return panel && panel->showing( );
		}

		void board_panel_answer( void* context, const char* map, boards::board_panel_t& panel ) {
			panel         = { };
			panel.m_count = 1;
			panel.m_rows[ 0 ].m_entry =
			    static_cast< std::int32_t >( static_cast< const log_t* >( context )->m_board_revision );
			copy_text( panel.m_rows[ 0 ].m_name, map );
		}

		std::uint32_t board_revision_answer( void* context ) {
			return static_cast< const log_t* >( context )->m_board_revision;
		}

		int feature_answer( void* context, feature_t which, bool& available ) {
			available = which == feature_t::pb_ghost;
			return available ? static_cast< const log_t* >( context )->m_ghost : 0;
		}

		bool set_feature_action( void* context, feature_t which, int value ) {
			if( which != feature_t::pb_ghost )
				return false;

			static_cast< log_t* >( context )->m_ghost = value;
			return log_action( context, value ? "ghost on" : "ghost off" );
		}

		struct rig_t {
			Ui                 m_ui;
			Events             m_events;
			game_state_t       m_state{ };
			log_t              m_log{ };
			Store              m_store;  // never opened: rows without PBs
			pause::PauseScreen m_screen;
			Config*            m_config{ };  // Confirm mode switches lives here when set

			bool start( ) {
				copy_text( m_state.m_map, "sp_a1_intro2" );
				m_state.m_challenge_mode = true;

				pause::pause_actions_t actions{ };
				actions.m_context          = &m_log;
				actions.m_resume           = &resume_action;
				actions.m_restart          = &restart_action;
				actions.m_settings         = &settings_action;
				actions.m_exit             = &exit_action;
				actions.m_quit             = &quit_action;
				actions.m_set_mode         = &set_mode_action;
				actions.m_paused           = &paused_answer;
				actions.m_load_chamber     = &load_chamber_action;
				actions.m_swap_view        = &swap_view_answer;
				actions.m_swap             = &swap_action;
				actions.m_run_going        = &run_going_answer;
				actions.m_session_settings = &session_settings_action;
				actions.m_picker           = &picker_answer;
				actions.m_open_picker      = &open_picker_action;
				actions.m_clicked          = &clicked_action;
				actions.m_panel_showing    = &panel_showing_answer;
				actions.m_restart_plan     = m_log.m_plan ? &restart_plan_answer : nullptr;

				pause::PauseScreen::sources_t sources{ };
				sources.m_ui              = &m_ui;
				sources.m_events          = &m_events;
				sources.m_state           = &m_state;
				sources.m_actions         = actions;
				sources.m_store           = &m_store;
				sources.m_chamber_actions = chamber_actions( );
				sources.m_config          = m_config;

				return m_screen.install( sources );
			}

			// the CM browser's actions the panel uses: a one-row board that
			// names the chamber it was asked for, and the ghost row.
			cm::cm_actions_t chamber_actions( ) {
				cm::cm_actions_t chamber{ };
				chamber.m_context        = &m_log;
				chamber.m_board_panel    = &board_panel_answer;
				chamber.m_board_revision = &board_revision_answer;
				chamber.m_feature        = &feature_answer;
				chamber.m_set_feature    = &set_feature_action;

				return chamber;
			}

			void frame( ) {
				m_events.dispatch( frame_event_t{ 0, 0.0f, &m_state } );
			}

			std::size_t listeners( ) const {
				return m_events.listener_count( event_t::frame );
			}
		};

		// it opens on Resume over the chamber, and nothing reaches it per
		// frame while it is closed; Escape resumes the game and closes it.
		bool test_screen_open( ) {
			// closed, nothing listens.
			rig_t rig;

			if( !rig.start( ) || rig.listeners( ) != 0 )
				return false;

			pause::PauseScreen& screen = rig.m_screen;
			const bool          opened = screen.open( ) && screen.showing( ) &&
			                    rig.m_ui.showing( pause::PauseScreen::screen_id ) && rig.listeners( ) == 1 &&
			                    screen.focus( ) == pause::entry_t::resume &&
			                    text_is( screen.view( ).m_map, "Portal Carousel" ) && screen.view( ).m_can_restart;
			rig.frame( );
			const bool stays = screen.showing( );

			// Escape resumes.
			screen.key( ui_key::escape );
			const bool resumed = !screen.showing( ) && !rig.m_ui.showing( pause::PauseScreen::screen_id ) &&
			                     rig.listeners( ) == 0 && rig.m_log.m_log == "resume;";

			// off: it doesn't open, so the stock menu does.
			screen.set_enabled( false );
			const bool off = !screen.open( ) && !screen.showing( ) && rig.listeners( ) == 0;
			screen.set_enabled( true );

			screen.remove( );
			return opened && stays && resumed && off && !screen.open( );
		}

		// one row for the Session settings panel to show.
		void add_ghost_row( Config& config ) {
			config.add( { "feature_pb_ghost", "client", "Challenge mode", "Ghost", "", setting_type_t::toggle, 0.0, 0.0,
			              1.0, nullptr } );
		}

		// one click on Resume with the Session settings panel open resumes and closes the panel: the entry acts,
		// then the menu's body hears the click. The click that opened the panel leaves it open.
		bool test_click_beside_session_panel( ) {
			// the menu and the panel, both installed.
			rig_t  rig;
			Config config;
			add_ghost_row( config );
			settings::SettingsScreen settings( config, rig.m_ui );
			settings::SessionPanel   panel;
			rig.m_log.m_panel = &panel;

			settings::SessionPanel::sources_t sources{ &rig.m_ui, &rig.m_events, &settings, nullptr };
			if( !rig.start( ) || !settings.install( ) || !panel.install( sources ) || !rig.m_screen.open( ) )
				return false;

			// the entry's click opens it; the body's hearing of that click doesn't close it.
			const bool alone  = !rig.m_screen.beside_panel( );
			const bool opened = panel.open( );
			rig.m_screen.clicked( );
			const bool stays = panel.showing( );
			rig.frame( );

			// while it is open, the menu makes room for it.
			const bool room = alone && rig.m_screen.beside_panel( );

			// one click on Resume: both, in the click's order.
			rig.m_screen.activate( pause::entry_t::resume );
			rig.m_screen.clicked( );
			const bool closed  = !panel.showing( ) && !rig.m_ui.showing( settings::SessionPanel::screen_id );
			const bool resumed = !rig.m_screen.showing( ) && rig.m_log.m_log == "resume;";

			// the next time the menu has all of its room again.
			const bool whole = rig.m_screen.open( ) && !rig.m_screen.beside_panel( );

			panel.remove( );
			rig.m_screen.remove( );

			if( !( opened && stays && room && closed && resumed && whole ) )
				std::printf( "  opened=%d stays=%d room=%d closed=%d resumed=%d whole=%d log=%s\n", opened, stays, room,
				             closed, resumed, whole, rig.m_log.m_log.c_str( ) );

			return opened && stays && room && closed && resumed && whole;
		}

		// the Session settings panel's side of a switch to Practice.
		struct panel_context_t {
			rig_t* m_rig;
			bool   m_practice;
		};

		bool panel_run_mode( void* data ) {
			return !static_cast< const panel_context_t* >( data )->m_practice;
		}

		void panel_practice( void* data ) {
			auto& own = *static_cast< panel_context_t* >( data );
			own.m_rig->m_screen.switch_mode( run_mode_t::practice, false );
			own.m_practice = true;
		}

		// Session settings' switch to Practice never asks, and its panel stays open.
		bool session_panel_switches_at_once( rig_t& rig, Config& config ) {
			pause::PauseScreen&      screen = rig.m_screen;
			settings::SettingsScreen settings( config, rig.m_ui );
			settings::SessionPanel   panel;
			panel_context_t          context{ &rig, false };

			settings::SessionPanel::sources_t sources{ &rig.m_ui, &rig.m_events, &settings, &context };
			sources.m_run_mode = &panel_run_mode;
			sources.m_practice = &panel_practice;

			rig.m_log.m_log.clear( );
			const bool opened = screen.open( ) && settings.install( ) && panel.install( sources ) && panel.open( );
			panel.switch_to_practice( );
			const bool switched = opened && panel.showing( ) && rig.m_ui.showing( settings::SessionPanel::screen_id ) &&
			                      !screen.confirming_switch( ) && rig.m_log.m_log == "practice;" && context.m_practice;

			panel.remove( );
			return switched;
		}

		// Confirm mode switches (on by default) makes the switch to Practice in a going run ask; off, it switches at
		// once while Restart, Exit and Quit still ask. Session settings' switch never asks, and its panel stays open.
		bool test_confirm_setting( ) {
			// the menu with a config.
			rig_t  rig;
			Config config;

			// a row for the panel to show.
			add_ghost_row( config );
			rig.m_config = &config;

			if( !rig.start( ) )
				return false;

			pause::PauseScreen&   screen  = rig.m_screen;
			const setting_id_t    setting = config.find( pause::PauseScreen::confirm_setting );
			const setting_info_t* info    = config.info( setting );

			const bool on = info && config.toggle( setting ) && std::strcmp( info->m_section, "Interface" ) == 0 &&
			                info->m_type == setting_type_t::toggle;

			// on: the first Tab asks.
			rig.m_log.m_run = true;
			screen.open( );
			screen.key( ui_key::tab );
			const bool asks = screen.confirming_switch( ) && rig.m_log.m_log.empty( );
			screen.key( ui_key::escape );

			// off: Tab switches at once; Restart still asks.
			config.set_toggle( setting, false );
			screen.open( );
			screen.key( ui_key::tab );
			const bool at_once = !screen.confirming_switch( ) && rig.m_log.m_log == "practice;";
			rig.m_events.dispatch( mode_changed_event_t{ run_mode_t::practice, run_mode_t::run } );
			screen.key( ui_key::tab );
			rig.m_events.dispatch( mode_changed_event_t{ run_mode_t::run, run_mode_t::practice } );
			screen.activate( pause::entry_t::quit );
			const bool quit_asks = screen.confirming( ) == pause::entry_t::quit && rig.m_log.m_log == "practice;run;";
			screen.key( ui_key::escape );

			// on again: Session settings' switch never asks, and the panel stays.
			config.set_toggle( setting, true );
			const bool panel_switch = session_panel_switches_at_once( rig, config );

			screen.remove( );

			if( !( on && asks && at_once && quit_asks && panel_switch ) )
				std::printf( "  on=%d asks=%d at_once=%d quit_asks=%d panel_switch=%d log=%s\n", on, asks, at_once,
				             quit_asks, panel_switch, rig.m_log.m_log.c_str( ) );

			return on && asks && at_once && quit_asks && panel_switch;
		}

		// the game's UI hiding without the menu (a second start press, a
		// gameui_hide from the console), the map ending, a load or the row
		// going off each close it without resuming again.
		bool test_screen_closes( ) {
			// the menu, over the chamber.
			rig_t rig;

			if( !rig.start( ) )
				return false;

			pause::PauseScreen& screen = rig.m_screen;
			screen.open( );
			rig.m_log.m_paused = false;
			rig.frame( );
			const bool hidden  = !screen.showing( ) && rig.listeners( ) == 0;
			rig.m_log.m_paused = true;

			screen.open( );
			rig.m_state.m_loading = true;
			rig.frame( );
			const bool loading    = !screen.showing( );
			rig.m_state.m_loading = false;

			screen.open( );
			rig.m_state.m_map[ 0 ] = '\0';
			rig.frame( );
			const bool left = !screen.showing( );
			copy_text( rig.m_state.m_map, "sp_a1_intro2" );

			screen.open( );
			screen.set_enabled( false );
			rig.frame( );
			const bool off = !screen.showing( ) && rig.listeners( ) == 0;

			screen.remove( );
			return hidden && loading && left && off && rig.m_log.m_log.empty( );
		}

		// Up and Down stop on Restart also where it can't act, and it says why; Enter and the entries
		// call the client: Restart and Exit close the menu first, Settings
		// opens over it, Tab switches the mode and the switch follows it.
		bool test_screen_entries( ) {
			// the menu over a challenge mode chamber.
			rig_t rig;

			if( !rig.start( ) )
				return false;

			pause::PauseScreen& screen = rig.m_screen;
			screen.open( );
			screen.key( ui_key::down );
			const bool restart_focus = screen.focus( ) == pause::entry_t::restart;
			screen.key( ui_key::enter );
			const bool restarted = !screen.showing( ) && rig.m_log.m_log == "restart;";

			// a fullgame map: Restart is greyed, and pressing it restarts nothing.
			copy_text( rig.m_state.m_map, "sp_a2_bts6" );
			rig.m_state.m_challenge_mode = false;
			screen.open( );
			screen.key( ui_key::down );
			const bool greyed = screen.focus( ) == pause::entry_t::restart &&
			                    text_is( screen.bottom_line( ), "Only in a challenge mode chamber" );
			screen.key( ui_key::enter );
			const bool refused = screen.showing( ) && rig.m_log.m_log == "restart;";
			screen.key( ui_key::up );
			const bool back = screen.focus( ) == pause::entry_t::resume;

			// Settings opens over it; F1 too.
			screen.key( ui_key::f1 );
			const bool settings = screen.showing( ) && screen.focus( ) == pause::entry_t::settings &&
			                      rig.m_log.m_log == "restart;settings;";

			// Tab asks the client to switch; the event moves the switch.
			screen.key( ui_key::tab );
			const bool asked = rig.m_log.m_log == "restart;settings;practice;" && screen.mode( ) == run_mode_t::run;
			rig.m_events.dispatch( mode_changed_event_t{ run_mode_t::practice, run_mode_t::run } );
			const bool switched = screen.mode( ) == run_mode_t::practice;

			// the bottom of the list, then Exit to menu and Quit.
			for( int step = 0; step < 6; ++step )
				screen.key( ui_key::down );

			const bool bottom = screen.focus( ) == pause::entry_t::quit;
			screen.key( ui_key::enter );
			const bool quit = rig.m_log.m_log == "restart;settings;practice;quit;";
			screen.activate( pause::entry_t::exit_to_menu );
			const bool exited = !screen.showing( ) && rig.listeners( ) == 0 &&
			                    rig.m_log.m_log == "restart;settings;practice;quit;exit;";

			screen.remove( );
			return restart_focus && restarted && greyed && refused && back && settings && asked && switched &&
			       bottom && quit && exited;
		}

		// what the restart key does in a full game run, in Practice and where it can't act.
		constexpr restart::reset_plan_t run_plan{ restart::reset_kind_t::start_map, "sp_a1_intro1", nullptr };
		constexpr restart::reset_plan_t level_plan{ restart::reset_kind_t::chamber, "restart_level", nullptr };
		constexpr restart::reset_plan_t no_plan{ restart::reset_kind_t::unavailable, nullptr, "[p2sr] restart: not available" };

		// the menu is open over a full game map, where Restart starts the run again.
		bool open_over_run( rig_t& rig ) {
			rig.m_log.m_plan = &run_plan;

			if( !rig.start( ) )
				return false;

			copy_text( rig.m_state.m_map, "sp_a2_bts6" );
			rig.m_state.m_challenge_mode = false;

			return rig.m_screen.open( );
		}

		// the mode changes to this one, where the restart key has this plan.
		void switch_to( rig_t& rig, run_mode_t mode, const restart::reset_plan_t& plan ) {
			const run_mode_t before = mode == run_mode_t::run ? run_mode_t::practice : run_mode_t::run;
			rig.m_log.m_plan        = &plan;
			rig.m_events.dispatch( mode_changed_event_t{ mode, before } );
		}

		// a switch in the open menu: Restart takes the new mode's name and note at once. the entry with the focus keeps
		// it, also a Restart that can't act any more.
		bool test_switch_renames_restart( ) {
			rig_t rig;

			if( !open_over_run( rig ) )
				return false;

			pause::PauseScreen&        screen = rig.m_screen;
			const pause::pause_view_t& view   = screen.view( );
			screen.key( ui_key::down );
			const bool run = screen.focus( ) == pause::entry_t::restart && view.m_restart_run &&
			                 text_is( view.m_restart_note, "The whole run again from its start" );

			switch_to( rig, run_mode_t::practice, level_plan );
			const bool level = screen.focus( ) == pause::entry_t::restart && view.m_can_restart &&
			                   !view.m_restart_run && text_is( view.m_restart_note, "The level again from its start" );

			switch_to( rig, run_mode_t::run, run_plan );
			const bool back = screen.focus( ) == pause::entry_t::restart && view.m_restart_run &&
			                  text_is( view.m_restart_note, "The whole run again from its start" );

			// it can't act any more.
			switch_to( rig, run_mode_t::practice, no_plan );
			const bool greyed = screen.focus( ) == pause::entry_t::restart && !view.m_can_restart &&
			                    text_is( screen.bottom_line( ), "Not available" );

			// Settings has the focus.
			switch_to( rig, run_mode_t::run, run_plan );
			screen.key( ui_key::f1 );
			switch_to( rig, run_mode_t::practice, no_plan );
			const bool stays = screen.focus( ) == pause::entry_t::settings && !view.m_can_restart;

			screen.remove( );

			if( !( run && level && back && greyed && stays ) )
				std::printf( "  run=%d level=%d back=%d greyed=%d stays=%d\n", run, level, back, greyed, stays );

			return run && level && back && greyed && stays;
		}

		// a switch drops the question Restart asked, and leaves a chamber list that is open as it is, even where Select
		// chamber opens the Workshop page from now on.
		bool test_switch_in_open_menu( ) {
			rig_t rig;

			if( !open_over_run( rig ) )
				return false;

			pause::PauseScreen& screen = rig.m_screen;
			rig.m_log.m_run            = true;
			screen.activate( pause::entry_t::restart );
			const bool asked = screen.confirming( ) == pause::entry_t::restart;
			switch_to( rig, run_mode_t::practice, level_plan );
			const bool dropped = screen.confirming( ) == pause::entry_t::count && rig.m_log.m_log.empty( );

			// with the list open.
			screen.activate( pause::entry_t::select_chamber );
			const std::int32_t picked = screen.picked( );
			rig.m_log.m_workshop      = true;
			switch_to( rig, run_mode_t::run, run_plan );
			const bool listed = screen.picking( ) && screen.picked( ) == picked && !screen.to_picker( );

			// opened again over the list, or closed and opened again, it reads the session anew.
			const bool over_list = screen.open( ) && !screen.picking( ) && screen.to_picker( );
			screen.key( ui_key::escape );
			switch_to( rig, run_mode_t::practice, level_plan );
			const bool anew = over_list && screen.open( ) && screen.to_picker( ) && !screen.view( ).m_restart_run;

			screen.remove( );

			if( !( asked && dropped && listed && anew ) )
				std::printf( "  asked=%d dropped=%d listed=%d anew=%d\n", asked, dropped, listed, anew );

			return asked && dropped && listed && anew;
		}

		// Select chamber per session: single player loads a single
		// player chamber in the current mode, a coop host a coop chamber for
		// both players in the same session, a coop guest and a demo nothing.
		bool test_chamber_select( ) {
			// single player, in and out of challenge mode.
			game_state_t state{ };
			copy_text( state.m_map, "sp_a1_intro2" );
			pause::pause_view_t view{ };
			pause::build_view( state, view );
			if( !( view.m_select == pause::chamber_select_t::single_player && view.m_can_select &&
			       text_is( view.m_select_note, "Another chamber, outside challenge mode" ) ) )
				return false;

			state.m_challenge_mode = true;
			pause::build_view( state, view );
			if( !( view.m_can_select && text_is( view.m_select_note, "Another chamber, still in challenge mode" ) ) )
				return false;

			if( !( pause::chamber_fits( view.m_select, "sp_a2_laser_intro" ) &&
			       !pause::chamber_fits( view.m_select, "mp_coop_doors" ) &&
			       !pause::chamber_fits( view.m_select, "sp_a2_bts6" ) && !pause::chamber_fits( view.m_select, nullptr ) ) )
				return false;

			// a coop host.
			copy_text( state.m_map, "mp_coop_doors" );
			state.m_coop_role = coop_role_t::host;
			pause::build_view( state, view );
			if( !( view.m_select == pause::chamber_select_t::coop_host && view.m_can_select &&
			       text_is( view.m_select_note, "You both move there, no new invite" ) ) )
				return false;

			if( !( pause::chamber_fits( view.m_select, "mp_coop_race_2" ) &&
			       !pause::chamber_fits( view.m_select, "sp_a1_intro2" ) &&
			       !pause::chamber_fits( view.m_select, "mp_coop_lobby_3" ) ) )
				return false;

			// a coop guest, then a demo.
			state.m_coop_role = coop_role_t::guest;
			pause::build_view( state, view );
			if( !( view.m_select == pause::chamber_select_t::coop_guest && !view.m_can_select &&
			       text_is( view.m_select_note, "The host picks the chamber" ) &&
			       !pause::chamber_fits( view.m_select, "mp_coop_race_2" ) ) )
				return false;

			state.m_coop_role     = coop_role_t::none;
			state.m_demo_playback = true;
			pause::build_view( state, view );
			if( !( view.m_select == pause::chamber_select_t::demo && !view.m_can_select &&
			       text_is( view.m_select_note, "Not while a demo plays" ) &&
			       !pause::chamber_fits( view.m_select, "sp_a1_intro2" ) ) )
				return false;

			// at the menu there is no session to load into.
			state = { };
			pause::build_view( state, view );

			return !view.m_can_select && text_is( view.m_select_note, "Not available here" );
		}

		// single player: the list opens on the chamber the player is in,
		// with only the single player chapters; the arrows pick, Escape goes
		// back to the entries, Enter closes the menu and loads the chamber.
		bool test_screen_select_single_player( ) {
			// open the list from the entry.
			rig_t rig;

			if( !rig.start( ) )
				return false;

			pause::PauseScreen& screen = rig.m_screen;
			screen.open( );
			screen.key( ui_key::down );
			screen.key( ui_key::down );
			const bool focused = screen.focus( ) == pause::entry_t::select_chamber;
			screen.key( ui_key::enter );
			const bool listed = screen.picking( ) && screen.chapter_tab_count( ) == 9 && screen.chapter( ) == 0 &&
			                    screen.picked( ) == cm::map_index( "sp_a1_intro2" ) && screen.chamber_count( ) > 2 &&
			                    text_is( screen.bottom_line( ), "The game is paused" );

			screen.key( ui_key::down );
			const bool stepped = screen.picked( ) == cm::map_index( "sp_a1_intro3" );

			// a coop course isn't the session's, a chamber of another chapter isn't listed.
			const bool refused =
			    !screen.show_chapter( static_cast< std::int32_t >( cm::chapter_of( "mp_coop_doors" ) ) ) &&
			    !screen.pick_chamber( cm::map_index( "sp_a2_laser_intro" ) ) && screen.chapter( ) == 0;

			screen.key( ui_key::escape );
			const bool back = screen.showing( ) && !screen.picking( ) &&
			                  screen.focus( ) == pause::entry_t::select_chamber && rig.m_log.m_log.empty( ) &&
			                  text_is( screen.bottom_line( ), "Another chamber, still in challenge mode" );

			// the next chapter, and load from it.
			screen.activate( pause::entry_t::select_chamber );
			screen.key( ui_key::right );
			const bool chapter = screen.chapter( ) == 1 && screen.picked( ) == cm::map_index( "sp_a2_laser_intro" );
			screen.key( ui_key::enter );
			const bool loaded = !screen.showing( ) && !screen.picking( ) &&
			                    rig.m_log.m_log == "load sp_a2_laser_intro;";

			screen.remove( );
			return focused && listed && stepped && refused && back && chapter && loaded;
		}

		// on a workshop map Select chamber opens the Workshop page over the menu, in place of the list.
		bool test_screen_select_workshop( ) {
			rig_t rig;

			if( !rig.start( ) )
				return false;

			pause::PauseScreen& screen = rig.m_screen;
			rig.m_log.m_workshop       = true;
			screen.open( );
			const bool noted = screen.to_picker( ) &&
			                   text_is( screen.view( ).m_select_note, "Another map from the Workshop page" );
			screen.activate( pause::entry_t::select_chamber );
			const bool over_menu = screen.showing( ) && !screen.picking( ) && rig.m_log.m_log == "page;";

			rig.m_log.m_workshop = false;
			screen.close( );
			screen.open( );
			screen.activate( pause::entry_t::select_chamber );
			const bool listed = !screen.to_picker( ) && screen.picking( ) && rig.m_log.m_log == "page;";

			screen.remove( );
			return noted && over_menu && listed;
		}

		// only a coop chamber played with a recorded partner, and nobody else, picks the next one on the Practice screen.
		bool test_picker_by_session( ) {
			using pause::picker_for;
			using pause::picker_t;

			game_state_t alone{ };
			copy_text( alone.m_map, "sp_a2_bts6" );
			alone.m_challenge_mode = true;

			game_state_t solo_coop = alone;
			copy_text( solo_coop.m_map, "mp_coop_doors" );
			solo_coop.m_coop_role   = coop_role_t::host;
			solo_coop.m_splitscreen = true;

			game_state_t host  = solo_coop;
			host.m_splitscreen = false;

			game_state_t guest = host;
			guest.m_coop_role  = coop_role_t::guest;

			game_state_t workshop = alone;
			copy_text( workshop.m_map, "workshop/123456789/my_map" );

			const bool partner = picker_for( solo_coop, true ) == picker_t::practice;
			const bool without = picker_for( solo_coop, false ) == picker_t::list &&
			                     picker_for( alone, false ) == picker_t::list;
			const bool online = picker_for( host, true ) == picker_t::list &&
			                    picker_for( guest, true ) == picker_t::list;
			const bool page = picker_for( workshop, false ) == picker_t::workshop &&
			                  picker_for( workshop, true ) == picker_t::workshop;

			return partner && without && online && page;
		}

		// coop: the host's list holds the coop courses only, and the pick
		// loads through the client (its changelevel); a guest's entry is
		// off and says the host picks, and nothing loads.
		bool test_screen_select_coop( ) {
			// the menu, not yet over a coop map.
			rig_t rig;

			if( !rig.start( ) )
				return false;

			pause::PauseScreen& screen = rig.m_screen;
			copy_text( rig.m_state.m_map, "mp_coop_doors" );
			rig.m_state.m_challenge_mode = false;
			rig.m_state.m_coop_role      = coop_role_t::host;
			screen.open( );
			screen.activate( pause::entry_t::select_chamber );
			const bool host = screen.picking( ) && screen.chapter_tab_count( ) == 6 &&
			                  screen.chapter( ) == static_cast< std::int32_t >( cm::chapter_of( "mp_coop_doors" ) ) &&
			                  screen.picked( ) == cm::map_index( "mp_coop_doors" ) && !screen.show_chapter( 0 );
			const bool picked = screen.pick_chamber( cm::map_index( "mp_coop_race_2" ) );
			screen.load_chamber( );
			const bool loaded = !screen.showing( ) && rig.m_log.m_log == "load mp_coop_race_2;";

			// the guest can't.
			rig.m_log.m_log.clear( );
			rig.m_state.m_coop_role = coop_role_t::guest;
			screen.open( );
			screen.activate( pause::entry_t::select_chamber );
			const bool guest = screen.showing( ) && !screen.picking( ) && !screen.view( ).m_can_select &&
			                   screen.focus( ) == pause::entry_t::select_chamber &&
			                   text_is( screen.bottom_line( ), "The host picks the chamber" );
			screen.load_chamber( );
			const bool nothing = rig.m_log.m_log.empty( );

			screen.remove( );
			return host && picked && loaded && guest && nothing;
		}

		// the picked chamber's panel is the CM browser's: it follows the pick and the chapter, B shows its board,
		// G its ghost toggle, the boards answering rebuild it at the next frame, and Escape still goes back.
		bool test_screen_select_panel( ) {
			// the list with the chamber's panel.
			rig_t rig;

			if( !rig.start( ) )
				return false;

			pause::PauseScreen&     screen = rig.m_screen;
			const cm::ChamberPanel& panel  = screen.panel( );
			screen.open( );
			const bool closed = panel.selected( ) < 0;
			screen.activate( pause::entry_t::select_chamber );
			const bool opened = panel.selected( ) == cm::map_index( "sp_a1_intro2" ) &&
			                    text_is( panel.detail( ).m_name, "Portal Carousel" ) &&
			                    !panel.toggle_value( cm::toggle_t::pb_ghost );

			screen.key( ui_key::down );
			const bool stepped = panel.selected( ) == cm::map_index( "sp_a1_intro3" ) &&
			                     text_is( panel.detail( ).m_name, "Portal Gun" );
			screen.key( ui_key::right );
			const bool chapter = panel.selected( ) == cm::map_index( "sp_a2_laser_intro" ) &&
			                     panel.selected( ) == screen.picked( );

			screen.key( ui_key::b );
			const bool board = panel.board_shown( ) && panel.board_panel( ).m_count == 1 &&
			                   text_is( panel.board_panel( ).m_rows[ 0 ].m_name, "sp_a2_laser_intro" );
			screen.key( ui_key::g );
			const bool ghost = panel.toggle_value( cm::toggle_t::pb_ghost ) && rig.m_log.m_log == "ghost on;";

			// a frame without news builds nothing; the boards answering rebuild it.
			rig.frame( );
			const bool quiet           = panel.board_panel( ).m_rows[ 0 ].m_entry == 0;
			rig.m_log.m_board_revision = 4;
			rig.frame( );
			const bool rebuilt = panel.board_panel( ).m_rows[ 0 ].m_entry == 4 && panel.board_shown( );

			screen.key( ui_key::escape );
			const bool back = screen.showing( ) && !screen.picking( );

			screen.remove( );
			return closed && opened && stepped && chapter && board && ghost && quiet && rebuilt && back;
		}

		// the panel takes the CM browser's keys: 1 to 4 open tabs, Tab walks the focus through the run settings and
		// out, a focused setting gets the arrows and Enter, and Escape gives the focus back before it leaves.
		bool test_screen_select_panel_keys( ) {
			// the panel inside the chamber list.
			rig_t rig;

			if( !rig.start( ) )
				return false;

			pause::PauseScreen&     screen = rig.m_screen;
			const cm::ChamberPanel& panel  = screen.panel( );
			screen.open( );
			screen.activate( pause::entry_t::select_chamber );

			screen.key( ui_key::digit_0 + 1 );
			const bool board = panel.board_shown( );
			screen.key( ui_key::digit_0 + 2 );
			const bool runs = !panel.board_shown( );

			// Tab: the ghost is the one run setting here; the list's arrows stay off it.
			screen.key( ui_key::tab );
			const bool focused = panel.focus( ) == cm::panel_focus_t::ghost;
			const auto picked  = screen.picked( );
			screen.key( ui_key::down );
			const bool held = screen.picked( ) == picked && panel.focus( ) == cm::panel_focus_t::ghost;
			screen.key( ui_key::enter );
			const bool toggled = panel.toggle_value( cm::toggle_t::pb_ghost ) && rig.m_log.m_log == "ghost on;" &&
			                     screen.picking( ) && screen.showing( );
			screen.key( ui_key::tab );
			const bool out = panel.focus( ) == cm::panel_focus_t::none;
			screen.key( ui_key::tab, true );
			screen.key( ui_key::escape );
			const bool kept = panel.focus( ) == cm::panel_focus_t::none && screen.picking( );
			screen.key( ui_key::escape );
			const bool back = !screen.picking( ) && screen.showing( );

			screen.remove( );
			return board && runs && focused && held && toggled && out && kept && back;
		}

		// the host swap's entry is hidden and passed over while no swap is offered; then it shows after Select chamber,
		// one entry both players press (no Decline), and follows the swap at each frame.
		bool test_screen_swap( ) {
			// a coop guest with no swap offered.
			rig_t rig;

			if( !rig.start( ) )
				return false;

			pause::PauseScreen& screen = rig.m_screen;
			copy_text( rig.m_state.m_map, "mp_coop_doors" );
			rig.m_state.m_coop_role = coop_role_t::guest;
			screen.open( );
			for( int step = 0; step < 3; ++step )
				screen.key( ui_key::down );

			const bool hidden = screen.focus( ) == pause::entry_t::settings;
			screen.activate( pause::entry_t::swap_host );
			const bool nothing = rig.m_log.m_log.empty( ) && screen.focus( ) == pause::entry_t::settings;

			// the partner pressed it: the same entry, pressed here too, and
			// Settings right below it.
			rig.m_log.m_swap = { true, true, "Swap host", "Ally pressed it: press it too and you host. The run ends",
			                     false };
			rig.frame( );
			screen.key( ui_key::up );
			const bool focus_swap = screen.focus( ) == pause::entry_t::swap_host;
			screen.key( ui_key::down );
			const bool next = screen.focus( ) == pause::entry_t::settings;
			screen.key( ui_key::up );
			screen.key( ui_key::enter );
			const bool acted = screen.showing( ) && rig.m_log.m_log == "swap;";

			// the swap moved on: the entry can't act, and says why.
			rig.m_log.m_swap = { true, false, "Swapping hosts", "Both of you go to a new session", true };
			rig.frame( );
			const bool running = screen.focus( ) == pause::entry_t::swap_host &&
			                     text_is( screen.bottom_line( ), "Both of you go to a new session" );
			screen.key( ui_key::enter );
			const bool refused = rig.m_log.m_log == "swap;";

			// the partner left: the entry goes, gives the focus back to Resume and can't be pressed any more.
			rig.m_log.m_swap = { };
			rig.frame( );
			const bool gone = screen.focus( ) == pause::entry_t::resume &&
			                  text_is( screen.bottom_line( ), "The game is paused" );
			screen.activate( pause::entry_t::swap_host );
			const bool dead = rig.m_log.m_log == "swap;" && screen.focus( ) == pause::entry_t::resume;

			screen.remove( );
			return hidden && nothing && focus_swap && next && acted && running && refused && gone && dead;
		}

		// a greyed entry takes the focus from the keys and says why it can't act. pressing it, even twice in a going run,
		// does nothing else, and the menu still opens on Resume.
		bool test_screen_greyed( ) {
			// a coop guest whose partner's client isn't known yet.
			rig_t rig;

			if( !rig.start( ) )
				return false;

			pause::PauseScreen& screen = rig.m_screen;
			rig.m_log.m_run            = true;
			rig.m_state.m_coop_role    = coop_role_t::guest;
			rig.m_log.m_swap           = { true, false, "Swap host", "Checking whether your partner runs the client", false };
			screen.open( );

			const struct {
				pause::entry_t m_entry;
				const char*    m_reason;
			} greyed[]{
			    { pause::entry_t::restart, "The host restarts the chamber" },
			    { pause::entry_t::select_chamber, "The host picks the chamber" },
			    { pause::entry_t::swap_host, "Checking whether your partner runs the client" },
			};

			// Down goes to each in turn, and Enter presses it twice.
			checks_t all;

			for( const auto& [ entry, reason ] : greyed ) {
				screen.key( ui_key::down );
				all( screen.focus( ) == entry && text_is( screen.bottom_line( ), reason ) );

				screen.key( ui_key::enter );
				screen.key( ui_key::enter );
				all( screen.focus( ) == entry && text_is( screen.bottom_line( ), reason ) );
				all( screen.showing( ) && !screen.picking( ) && screen.confirming( ) == pause::entry_t::count );
			}

			all( rig.m_log.m_log.empty( ) );

			// opened again, it starts on Resume.
			screen.key( ui_key::escape );
			screen.open( );
			all( screen.focus( ) == pause::entry_t::resume && text_is( screen.bottom_line( ), "The game is paused" ) );

			screen.remove( );
			return all.m_passed;
		}

		// a greyed entry says that it isn't available where nobody says why.
		bool test_screen_no_reason( ) {
			// neither the restart key's plan nor the swap has a reason.
			constexpr restart::reset_plan_t silent_plan{ restart::reset_kind_t::unavailable, nullptr, nullptr };
			rig_t                           rig;
			rig.m_log.m_plan = &silent_plan;
			rig.m_log.m_swap = { true, false, "Swap host", "", false };

			if( !rig.start( ) || !rig.m_screen.open( ) )
				return false;

			pause::PauseScreen& screen = rig.m_screen;
			screen.key( ui_key::down );
			const bool restart = screen.focus( ) == pause::entry_t::restart &&
			                     text_is( screen.bottom_line( ), "Not available here" );
			screen.key( ui_key::down );
			screen.key( ui_key::down );
			const bool swap = screen.focus( ) == pause::entry_t::swap_host &&
			                  text_is( screen.bottom_line( ), "Not available here" );

			screen.remove( );
			return restart && swap;
		}

		// pause.rml in RmlUi itself, over the values the tests below need of its model.
		class PausePage {
		public:
			~PausePage( ) {
				Rml::Shutdown( );
			}

			PausePage( ) {
				Rml::SetSystemInterface( &m_clock );
				Rml::SetRenderInterface( &m_render );
				Rml::Initialise( );
				register_page_turn_element( );
				m_context = Rml::CreateContext( "pause_page", { 1280, 720 } );
			}

			PausePage( const PausePage& )            = delete;
			PausePage& operator=( const PausePage& ) = delete;

			bool open( ) {
				// what the page reads, and what it sends.
				Rml::DataModelConstructor model = m_context->CreateDataModel( "pause" );
				model.Bind( "focus", &m_focus );
				model.Bind( "picking", &m_picking );
				model.Bind( "beside_panel", &m_beside_panel );
				model.Bind( "confirm", &m_confirm );
				model.Bind( "can_restart", &m_can_restart );
				model.Bind( "bottom_line", &m_bottom_line );
				model.BindEventCallback( "focus", &PausePage::focus_sent, this );
				model.BindEventCallback( "select", &PausePage::press_sent, this );
				m_model = model.GetModelHandle( );

				// the page, inside the template that brings the theme.
				m_document = m_context->LoadDocument( fixture_path( "../src/ui/screens/pause/pause.rml" ) );
				if( !m_document || !m_document->GetElementById( "screen-content" ) ) {
					std::printf( "  pause.rml or its theme wasn't found\n" );
					return false;
				}

				m_document->Show( );
				settle( );

				return true;
			}

			// frames until every fade has ended.
			void settle( ) {
				m_model.DirtyAllVariables( );

				for( int frame = 0; frame < 3; ++frame ) {
					m_clock.m_time += 1.0;
					m_context->Update( );
				}
			}

			Rml::Element* entry( pause::entry_t which ) {
				const std::string number = std::to_string( static_cast< std::int32_t >( which ) );
				return m_document->QuerySelector( "[data-event-click=\"select(" + number + ")\"]" );
			}

			// the pointer goes to the middle of an entry.
			void point_at( pause::entry_t which ) {
				Rml::Element*       target = entry( which );
				const Rml::Vector2f corner = target->GetAbsoluteOffset( Rml::BoxArea::Border );
				const Rml::Vector2f middle = corner + target->GetBox( ).GetSize( Rml::BoxArea::Border ) * 0.5f;
				m_context->ProcessMouseMove( static_cast< int >( middle.x ), static_cast< int >( middle.y ), 0 );
				settle( );
			}

			void click( ) {
				m_context->ProcessMouseButtonDown( 0, 0 );
				m_context->ProcessMouseButtonUp( 0, 0 );
				settle( );
			}

			Rml::ElementDocument* document( ) const noexcept {
				return m_document;
			}

			Rml::Context* context( ) const noexcept {
				return m_context;
			}

			// the bound values, and how often an entry was pressed.
			int         m_focus{ };
			bool        m_picking{ };
			bool        m_beside_panel{ };
			int         m_confirm{ -1 };
			bool        m_can_restart{ };
			Rml::String m_bottom_line{ "The game is paused" };
			int         m_presses{ };

		private:
			void focus_sent( Rml::DataModelHandle, Rml::Event&, const Rml::VariantList& arguments ) {
				m_focus = arguments[ 0 ].Get< int >( );
			}

			void press_sent( Rml::DataModelHandle, Rml::Event&, const Rml::VariantList& ) {
				++m_presses;
			}

			moving_clock_t        m_clock;
			list_render_t         m_render;
			Rml::Context*         m_context{ };
			Rml::DataModelHandle  m_model;
			Rml::ElementDocument* m_document{ };
		};

		// on the page a greyed entry takes the pointer like the others: it gets the focus, and a click presses it. it has
		// their focus bar, but its name is dim.
		bool test_page_greyed( ) {
			PausePage page;

			if( !page.open( ) )
				return false;

			// the pointer goes to Restart, which can't act, and presses it.
			page.point_at( pause::entry_t::restart );
			page.click( );
			const bool sent = page.m_focus == static_cast< int >( pause::entry_t::restart ) && page.m_presses == 1;

			const Rml::ComputedValues& look       = page.entry( pause::entry_t::restart )->GetComputedValues( );
			const Rml::Colourb         greyed     = look.color( );
			const Rml::Colourb         background = look.background_color( );
			const Rml::Colourb         bar        = look.border_left_color( );
			const bool                 whole      = look.opacity( ) == 1.0f;

			// the same entry when it can act.
			page.m_can_restart = true;
			page.settle( );
			const bool same_bar = whole && bar == look.border_left_color( ) && background == look.background_color( );
			const bool dim      = greyed.alpha < look.color( ).alpha;

			if( !( sent && same_bar && dim ) )
				std::printf( "  focus=%d presses=%d same_bar=%d dim=%d\n", page.m_focus, page.m_presses, same_bar, dim );

			return sent && same_bar && dim;
		}

		// the last sound the page asked for.
		void keep_sound( void* context, ui_sound_t sound, const char*, float ) {
			*static_cast< ui_sound_t* >( context ) = sound;
		}

		// a click on a greyed entry sounds as something that can't be done, one on an entry that acts as a click.
		bool test_page_greyed_sound( ) {
			// the listener goes after the page, which lets go of it.
			UiSounds   sounds;
			ui_sound_t played{ };
			sounds.set_player( &keep_sound, &played );

			PausePage page;
			if( !page.open( ) )
				return false;

			sounds.listen( page.context( ) );

			page.point_at( pause::entry_t::restart );
			page.click( );
			sounds.play_pending( );
			const bool refused = played == ui_sound_t::error;

			page.m_can_restart = true;
			page.settle( );
			page.click( );
			sounds.play_pending( );
			const bool acts = played == ui_sound_t::click;

			if( !( refused && acts ) )
				std::printf( "  refused=%d acts=%d played=%s\n", refused, acts, ui_sound_name( played ) );

			return refused && acts;
		}

		// beside the Session settings panel the header's badge and switch and the footer's keys fade out, and nothing
		// else moves.
		bool test_page_beside_panel( ) {
			PausePage page;

			if( !page.open( ) )
				return false;

			Rml::Element* const actions = page.document( )->QuerySelector( ".screen-actions" );
			Rml::Element* const keys    = page.document( )->QuerySelector( ".screen-footer .hints" );
			Rml::Element* const status  = page.document( )->QuerySelector( ".screen-footer .status" );
			const Rml::Vector2f place   = status->GetAbsoluteOffset( );
			const bool          shown   = actions->IsVisible( true ) && keys->IsVisible( true );

			page.m_beside_panel = true;
			page.settle( );
			const bool gone  = !actions->IsVisible( true ) && !keys->IsVisible( true );
			const bool still = status->IsVisible( true ) && status->GetAbsoluteOffset( ) == place;

			page.m_beside_panel = false;
			page.settle( );
			const bool back = actions->IsVisible( true ) && keys->IsVisible( true );

			if( !( shown && gone && still && back ) )
				std::printf( "  shown=%d gone=%d still=%d back=%d\n", shown, gone, still, back );

			return shown && gone && still && back;
		}

		// an entry's tag stands beside its name: the name has the same room with and without it.
		bool test_page_tags( ) {
			PausePage page;
			page.m_can_restart = true;

			if( !page.open( ) )
				return false;

			page.point_at( pause::entry_t::restart );
			Rml::Element* const entry       = page.entry( pause::entry_t::restart );
			Rml::Element* const name        = entry->QuerySelector( ".menu-title" );
			Rml::Element* const unavailable = entry->QuerySelector( ".menu-tag" );
			Rml::Element* const ask         = entry->QuerySelector( ".menu-tag.ask" );
			const float         room        = name->GetBox( ).GetSize( ).x;

			// the tags that show, with the name's room unchanged.
			const auto shows = [ & ]( bool greyed_tag, bool ask_tag ) {
				return unavailable->GetComputedValues( ).opacity( ) == ( greyed_tag ? 1.0f : 0.0f ) &&
				       ask->GetComputedValues( ).opacity( ) == ( ask_tag ? 1.0f : 0.0f ) &&
				       name->GetBox( ).GetSize( ).x == room;
			};

			const bool acts = shows( false, false );

			// asking for a second press.
			page.m_confirm = static_cast< int >( pause::entry_t::restart );
			page.settle( );
			const bool asks = shows( false, true );

			// greyed.
			page.m_confirm     = -1;
			page.m_can_restart = false;
			page.settle( );
			const bool greyed = shows( true, false );

			if( !( acts && asks && greyed ) )
				std::printf( "  acts=%d asks=%d greyed=%d room=%g\n", acts, asks, greyed, room );

			return acts && asks && greyed;
		}

		// the bottom line shows what the screen says, and fades in again with other words.
		bool test_page_bottom_line( ) {
			PausePage page;

			if( !page.open( ) )
				return false;

			Rml::Element* line = page.document( )->QuerySelector( ".screen-footer page-turn" );
			if( !line )
				return false;

			const bool paused = text_is( line->GetInnerRML( ).c_str( ), "The game is paused" );
			const bool turned = line->IsClassSet( "turned" );

			page.m_bottom_line = "The host picks the chamber";
			page.settle( );

			return paused && text_is( line->GetInnerRML( ).c_str( ), "The host picks the chamber" ) &&
			       line->IsClassSet( "turned" ) != turned;
		}

		// a held Tab switches between Run and Practice once. in the chamber browser it goes on moving the place.
		bool test_page_held_tab( ) {
			PausePage page;

			if( !page.open( ) )
				return false;

			queued_input_t held{ };
			held.m_event.m_kind = os::input_kind_t::key_down;
			held.m_event.m_key  = os::key_t::tab;
			held.m_repeat       = true;
			const bool menu     = reaches_screens( held, page.context( )->GetFocusElement( ) );

			page.m_picking = true;
			page.settle( );
			const bool browser = reaches_screens( held, page.context( )->GetFocusElement( ) );

			page.m_picking = false;
			page.settle( );
			const bool back = reaches_screens( held, page.context( )->GetFocusElement( ) );

			if( menu || !browser || back )
				std::printf( "  menu=%d browser=%d back=%d\n", menu, browser, back );

			return !menu && browser && !back;
		}

		// the takeover waits for the client module (never loaded in a test)
		// and hooks nothing until then.
		bool test_takeover( ) {
			// a takeover that opens nothing.
			Events                   events;
			PauseTakeover            takeover;
			PauseTakeover::sources_t sources{ };
			sources.m_events = &events;
			sources.m_open   = []( void* ) { return true; };

			const bool   refused   = !takeover.install( { &events, nullptr, nullptr, nullptr, nullptr } );
			const bool   installed = takeover.install( sources ) && events.listener_count( event_t::frame ) == 1;
			game_state_t state{ };

			for( std::uint32_t frame = 0; frame <= frontend::find_interval_frames; ++frame )
				events.dispatch( frame_event_t{ frame, 0.0f, &state } );

			const bool waiting = !takeover.hooked( ) && !takeover.game_ui_visible( ) &&
			                     events.listener_count( event_t::frame ) == 1;

			takeover.remove( );
			return refused && installed && waiting && events.listener_count( event_t::frame ) == 0;
		}

		// in a going run Tab to Practice asks and the next Tab switches; back to Run never asks.
		bool practice_asks_once( rig_t& rig ) {
			pause::PauseScreen& screen = rig.m_screen;
			screen.key( ui_key::tab );
			const bool asks = screen.confirming_switch( ) && rig.m_log.m_log == "restart;quit;";
			screen.key( ui_key::tab );
			const bool switched = !screen.confirming_switch( ) && rig.m_log.m_log == "restart;quit;practice;";
			rig.m_events.dispatch( mode_changed_event_t{ run_mode_t::practice, run_mode_t::run } );
			screen.key( ui_key::tab );
			const bool back = rig.m_log.m_log == "restart;quit;practice;run;";

			return asks && switched && back;
		}

		// while a run's timer goes, Restart, Exit, Quit and the switch to Practice ask first; Escape or another entry
		// drops the question. Without a going run they act at once, and Session settings opens its panel.
		bool test_screen_confirm( ) {
			// a run going: Restart asks.
			rig_t rig;

			if( !rig.start( ) )
				return false;

			pause::PauseScreen& screen = rig.m_screen;
			rig.m_log.m_run            = true;
			screen.open( );
			screen.key( ui_key::down );
			screen.key( ui_key::enter );
			const bool asked = screen.showing( ) && screen.confirming( ) == pause::entry_t::restart &&
			                   rig.m_log.m_log.empty( ) &&
			                   text_is( screen.bottom_line( ), "Leave the run? Press it again to confirm" );
			screen.key( ui_key::escape );
			const bool dropped = screen.showing( ) && screen.confirming( ) == pause::entry_t::count &&
			                     rig.m_log.m_log.empty( ) &&
			                     text_is( screen.bottom_line( ), "A new attempt, like the restart key" );
			screen.key( ui_key::enter );
			screen.key( ui_key::enter );
			const bool restarted = !screen.showing( ) && rig.m_log.m_log == "restart;";

			// another entry drops it; Exit and Quit ask the same way.
			screen.open( );
			screen.activate( pause::entry_t::exit_to_menu );
			const bool exit_asks = screen.confirming( ) == pause::entry_t::exit_to_menu &&
			                       screen.focus( ) == pause::entry_t::exit_to_menu;
			screen.key( ui_key::up );
			const bool moved = screen.confirming( ) == pause::entry_t::count && rig.m_log.m_log == "restart;";
			screen.activate( pause::entry_t::quit );
			const bool quit_asks = screen.confirming( ) == pause::entry_t::quit && rig.m_log.m_log == "restart;";
			screen.activate( pause::entry_t::quit );
			const bool quit = rig.m_log.m_log == "restart;quit;" && screen.confirming( ) == pause::entry_t::count;

			const bool switching = practice_asks_once( rig );

			// without a going run nothing asks; Session settings opens its panel.
			rig.m_log.m_run = false;
			rig.m_log.m_log.clear( );
			screen.activate( pause::entry_t::session_settings );
			screen.activate( pause::entry_t::exit_to_menu );
			const bool at_once = !screen.showing( ) && rig.m_log.m_log == "session;exit;";

			screen.remove( );
			return asked && dropped && restarted && exit_asks && moved && quit_asks && quit && switching && at_once;
		}

		const test_t tests[]{
		    { "pause view", &test_view },
		    { "pause restart follows the restart key", &test_restart_plan },
		    { "pause screen opens and resumes", &test_screen_open },
		    { "pause click beside the session panel", &test_click_beside_session_panel },
		    { "pause confirm mode switches setting", &test_confirm_setting },
		    { "pause screen closes with the game", &test_screen_closes },
		    { "pause screen entries", &test_screen_entries },
		    { "pause mode switch renames Restart", &test_switch_renames_restart },
		    { "pause mode switch in the open menu", &test_switch_in_open_menu },
		    { "pause select chamber per session", &test_chamber_select },
		    { "pause select chamber in single player", &test_screen_select_single_player },
		    { "pause select chamber on a workshop map", &test_screen_select_workshop },
		    { "pause select chamber by session", &test_picker_by_session },
		    { "pause select chamber in coop", &test_screen_select_coop },
		    { "pause select chamber panel", &test_screen_select_panel },
		    { "pause select chamber panel keys", &test_screen_select_panel_keys },
		    { "pause host swap entries", &test_screen_swap },
		    { "pause greyed entries say why", &test_screen_greyed },
		    { "pause greyed entries without a reason", &test_screen_no_reason },
		    { "pause page greyed entry under the pointer", &test_page_greyed },
		    { "pause page greyed entry sound", &test_page_greyed_sound },
		    { "pause page beside the session panel", &test_page_beside_panel },
		    { "pause page tags leave the names their room", &test_page_tags },
		    { "pause page bottom line", &test_page_bottom_line },
		    { "pause page held Tab", &test_page_held_tab },
		    { "pause asks before leaving a run", &test_screen_confirm },
		    { "pause takeover waits for the client", &test_takeover },
		};
	}

	test_table_t pause_tests( ) noexcept {
		return make_table( tests );
	}
}

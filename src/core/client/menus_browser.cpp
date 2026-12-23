#include "menus_part.h"

#include "config.h"
#include "console.h"
#include "coop_part.h"
#include "custom_actions/custom_actions.h"
#include "custom_actions/custom_actions_page.h"
#include "demos_part.h"
#include "events.h"
#include "feature_table.h"
#include "game_part.h"
#include "hud/hud.h"
#include "hud/hud_editor.h"
#include "import/livesplit_import.h"
#include "load_hooks.h"
#include "loading/boot_screen.h"
#include "loading/loading_screen.h"
#include "mod_loader.h"
#include "run_part.h"
#include "screen_input.h"
#include "settings/feature_settings.h"
#include "startup_stages.h"
#include "triggers/triggers.h"
#include "ui.h"
#include "ui_backend.h"
#include "update_check/update_check.h"
#include "viewsnaps/viewsnaps.h"
#include "viewsnaps/viewsnaps_base.h"
#include "vulkan_layer.h"

#include <cstdint>
#include <string>

namespace p2sr {

	namespace {
		// without a partner, the coop lobby hosts the chamber; the map
		// starts from there, as a coop session.
		bool host_in_lobby( void* context, const char* map, bool practice ) {
			auto& client = *static_cast< Client* >( context );
			if( !client.feature_active( feature_t::coop_lobby ) )
				return false;
			client.menus( ).m_cm_finish.set_chamber_list( cm::chamber_list_t::browser );
			if( practice ) {
				if( !client.coop( ).m_coop_lobby.open( map ) )
					return false;
				client.set_mode( run_mode_t::practice );
				return true;
			}
			// the chamber hosted for a Run-mode attempt: the check may come first.
			return client.menus( ).m_preflight.start(
			    { []( void* context, const char* target, const char* ) {
				     return static_cast< Client* >( context )->coop( ).m_coop_lobby.open( target );
			     },
			      context, map, nullptr } );
		}

		// the faster of the board's PB demo and the local one.
		bool watch_pb( void* context, const char* map ) {
			auto& client = *static_cast< Client* >( context );
			if( client.menus( ).m_boards.downloading( ) ) {
				client.ui( ).toast( "Another demo is still downloading", toast_t::info );
				return true;
			}

			demo_t     local{ };
			const bool known = client.demos( ).local_pb( map, local );
			if( client.feature_active( feature_t::leaderboards ) &&
			    client.menus( ).m_boards.watch_own( map, known ? local.m_ticks : no_time ) ) {
				client.ui( ).toast( "Getting your PB's demo from the boards", toast_t::info );
				return true;
			}

			return known && client.demos( ).play_local_pb( map );
		}

		// whether the demo of this partner on a board can be played with.
		cm::partner_ready_t partner_ready( void* context, const char* map, std::int64_t demo ) {
			robot_t robot{ };
			switch( static_cast< Client* >( context )->menus( ).m_boards.demo_robot( map, demo, robot ) ) {
			case boards::run_status_t::ready:
				return cm::partner_ready_t::ready;
			case boards::run_status_t::downloading:
				return cm::partner_ready_t::waiting;
			default:
				return cm::partner_ready_t::failed;
			}
		}

		// Practice with this partner on a board, with the player whose
		// demo it is as the partner: their run becomes the chosen
		// one, which the partner plays and the timer compares against, as
		// Compare makes it, and the player plays the other robot.
		bool practice_partner( void* context, const char* map, std::int64_t demo ) {
			Client& client = *static_cast< Client* >( context );
			robot_t partner{ };
			if( client.menus( ).m_boards.demo_robot( map, demo, partner ) != boards::run_status_t::ready ||
			    !client.menus( ).m_boards.compare_demo( map, demo ) )
				return false;

			client.run( ).m_timer.set_comparison( timer::comparison_t::board_run );
			client.coop( ).m_recorded_partner.set_player_robot( partner == robot_t::blue ? robot_t::orange
			                                                                             : robot_t::blue );
			console_detail( "[p2sr] board: practice with the %s player of demo %lld on %s\n",
			                partner == robot_t::blue ? "blue" : "orange", static_cast< long long >( demo ), map );
			client.menus( ).m_cm_finish.set_chamber_list( cm::chamber_list_t::browser );
			return client.coop( ).start_partner( map );
		}

		// Next chamber passes the menu, which ends a recorded-partner
		// session; the next chamber carries it on. the session keeps
		// its chamber list, though the browser's Play marks its own.
		bool next_chamber( void* context, const char* map ) {
			auto& client = *static_cast< Client* >( context );
			if( client.coop( ).m_recorded_partner.left_to_menu( ) )
				return client.coop( ).start_partner( map );

			const cm::chamber_list_t list    = client.menus( ).m_cm_finish.chamber_list( );
			const bool               started = client.menus( ).m_cm.play_map( map );
			client.menus( ).m_cm_finish.set_chamber_list( list );
			return started;
		}

		// the attempt's demo, filed at the finish, through the
		// browser's watch flow, which opens the session's list at the end;
		// the panel asks from the menu, the map left.
		bool watch_finished_demo( void* context, const char* title ) {
			auto&             client = *static_cast< Client* >( context );
			const std::string path   = client.demos( ).m_demos.finished_demo( );
			if( path.empty( ) )
				return false;

			// its move into the demos folder lands first.
			client.demos( ).m_demos.flush( );
			const bool played = client.demos( ).m_cm_watch.play( path.c_str( ), title );
			if( played )
				console_detail( "[p2sr] run finished: watch demo plays: %s\n", path.c_str( ) );
			else
				console_print( "[p2sr] run finished: watch demo couldn't play: %s\n", path.c_str( ) );
			return played;
		}
	}

	void MenusPart::install_browser( ) {
		cm::cm_actions_t cm_actions{ };
		cm_actions.m_context  = m_client;
		cm_actions.m_run_mode = &play_in_run_mode;

		// a chamber started here comes back here.
		cm_actions.m_play = []( void* context, const char* map ) {
			auto& client = *static_cast< Client* >( context );
			client.menus( ).m_cm_finish.set_chamber_list( cm::chamber_list_t::browser );
			return client.run( ).play_chamber( map );
		};
		cm_actions.m_practice = []( void* context, const char* map ) {
			auto& client = *static_cast< Client* >( context );
			client.menus( ).m_cm_finish.set_chamber_list( cm::chamber_list_t::browser );
			client.set_mode( run_mode_t::practice );
			return client.run( ).play_chamber( map );
		};
		cm_actions.m_partner = []( void* context ) {
			const auto& client = *static_cast< const Client* >( context );
			return cm::coop_partner_ready( client.game_state( ).m_coop_role, client.game( ).m_engine.coop_partner( ) );
		};

		cm_actions.m_coop_lobby = &host_in_lobby;
		cm_actions.m_feature    = []( void* context, feature_t which, bool& available ) {
            const auto& client = *static_cast< const Client* >( context );
            available          = client.feature_available( which );
            return client.feature( which );
		};
		cm_actions.m_set_feature = member_callback< &Client::set_feature >;

		cm_actions.m_watch = &watch_pb;
		add_board_actions( cm_actions );

		cm::CmScreen::sources_t cm_sources{ };
		cm_sources.m_ui       = &m_client->ui( );
		cm_sources.m_store    = &m_client->store( );
		cm_sources.m_config   = &m_client->config( );
		cm_sources.m_events   = &m_client->events( );
		cm_sources.m_attempts = &m_client->run( ).m_attempts;
		cm_sources.m_actions  = cm_actions;

		m_client->require( m_cm.install( cm_sources ),
		                   "the challenge mode browser couldn't start: the UI refused its document or data" );
	}

	// the boards' part of the browser: its panel, watching, comparing and
	// practising with a run's partner.
	void MenusPart::add_board_actions( cm::cm_actions_t& cm_actions ) {
		cm_actions.m_board       = member_callback< &Client::menus, &MenusPart::m_boards, &boards::Boards::lookup >;
		cm_actions.m_board_panel = []( void* context, const char* map, boards::board_panel_t& panel ) {
			Client& client = *static_cast< Client* >( context );
			client.menus( ).m_boards.panel( map, panel, client.run( ).m_timer.comparison( ) );
		};

		// a board run becomes what the timer's splits compare against.
		cm_actions.m_compare_run = []( void* context, const char* map, std::int32_t row ) {
			Client& client = *static_cast< Client* >( context );
			if( !client.menus( ).m_boards.compare( map, row ) )
				return false;

			client.run( ).m_timer.set_comparison( timer::comparison_t::board_run );
			return true;
		};
		cm_actions.m_watch_run = member_callback< &Client::menus, &MenusPart::m_boards, &boards::Boards::watch >;
		cm_actions.m_watch_video =
		    member_callback< &Client::menus, &MenusPart::m_boards, &boards::Boards::watch_video >;
		cm_actions.m_cancel_download =
		    member_callback< &Client::menus, &MenusPart::m_boards, &boards::Boards::cancel_download >;
		cm_actions.m_board_revision =
		    member_callback< &Client::menus, &MenusPart::m_boards, &boards::Boards::revision >;
		cm_actions.m_board_history = member_callback< &Client::menus, &MenusPart::m_boards, &boards::Boards::history >;
		cm_actions.m_board_pending = member_callback< &Client::menus, &MenusPart::m_boards, &boards::Boards::pending >;
		cm_actions.m_board_hold    = member_callback< &Client::menus, &MenusPart::m_boards, &boards::Boards::hold >;

		cm_actions.m_partner_ready    = &partner_ready;
		cm_actions.m_practice_partner = &practice_partner;
		cm_actions.m_partner_offered  = &partner_offered;
		cm_actions.m_avatar           = member_callback< &Client::coop, &CoopPart::m_match_lobby, &MatchLobby::avatar >;

		// without the boards the browser keeps its own panel only.
		if( !m_client->feature_available( feature_t::leaderboards ) ) {
			cm_actions.m_board_panel      = nullptr;
			cm_actions.m_compare_run      = nullptr;
			cm_actions.m_partner_ready    = nullptr;
			cm_actions.m_practice_partner = nullptr;
		}
	}

	void MenusPart::install_finish( ) {
		// the run-finished panel replaces the stock scoreboard,
		// which hide_cm_popup keeps closed: it opens at each challenge
		// mode finish while that row is active (finish_opened).

		cm::finish_actions_t finish_actions{ };
		finish_actions.m_context = m_client;
		finish_actions.m_restart = []( void* context ) {
			return static_cast< Client* >( context )->run( ).request_restart( );
		};

		finish_actions.m_next  = &next_chamber;
		finish_actions.m_leave = member_callback< &Client::menus, &MenusPart::leave_map >;

		finish_actions.m_watch = &watch_finished_demo;

		// the stock scoreboard pauses the game: its leaderboard_open runs
		// gameui_activate, and the GameUI's activation sends setpause
		// nomsg (docs/re/frontend.md). the panel does the same, and the
		// pause takeover keeps any menu from opening over it; without the
		// takeover the stock in-game menu would, so the game runs on.
		// gameui_hide, the stock Resume, ends it after Restart, Watch
		// demo and Esc; Next and Back leave the map, which ends it.
		finish_actions.m_pause = []( void* context ) {
			auto& client = *static_cast< Client* >( context );
			return client.menus( ).m_pause_takeover.hooked( ) && client.run_command( "gameui_activate" );
		};
		finish_actions.m_resume = member_callback< &Client::menus, &MenusPart::resume_game >;
		finish_actions.m_paused =
		    member_callback< &Client::menus, &MenusPart::m_pause_takeover, &PauseTakeover::game_ui_visible >;
		finish_actions.m_watch_board =
		    member_callback< &Client::menus, &MenusPart::m_boards, &boards::Boards::watch_demo >;
		finish_actions.m_comparison =
		    member_callback< &Client::run, &RunPart::m_timer, &timer::Timer::comparison_splits >;
		finish_actions.m_friend_ids =
		    member_callback< &Client::coop, &CoopPart::m_match_lobby, &MatchLobby::friend_ids >;
		finish_actions.m_avatar = member_callback< &Client::coop, &CoopPart::m_match_lobby, &MatchLobby::avatar >;

		m_client->require(
		    m_cm_finish.install( { &m_client->ui( ), &m_client->events( ), finish_actions, &m_client->store( ),
		                           m_cm.actions( ), &m_boards, &m_client->config( ) } ) &&
		        m_client->events( ).add_listener< timer_finish_event_t >(
		            []( void* context, const timer_finish_event_t& event ) {
			            if( event.m_timer == timer_kind_t::challenge_mode )
				            static_cast< Client* >( context )->run( ).finish_opened( );
		            },
		            m_client ),
		    "the run-finished panel couldn't start: the UI refused its document or data" );
	}
}

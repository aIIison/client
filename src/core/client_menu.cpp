#include "client.h"

#include "callback.h"
#include "cm_maps.h"
#include "console.h"
#include "demos/demo_positions.h"
#include "demos/demo_timing.h"
#include "os.h"
#include "shell.h"
#include "text.h"
#include "version.h"

#include <cstdio>
#include <cstring>
#include <vector>

namespace p2sr {
	// a coop map with a recorded partner (#797): Solo Co-op even beside a
	// partner, always in challenge mode (#833).
	bool Client::start_partner( const char* map ) {
		set_mode( run_mode_t::practice );
		if( !m_recorded_partner.arm( map ) )
			return false;
		// a Solo Co-op session changes its level, as Select chamber does: seen
		// in game, start_solo_coop from one loads the map and never joins it.
		if( m_game_state.m_map[ 0 ] && m_game_state.m_splitscreen ? resume_game( ) && start_map( map, true ) : start_solo_coop( map, true ) )
			return true;
		m_recorded_partner.stop( );
		return false;
	}

	void Client::install_menus( ) {
		// the main menu shows whenever the game is at its own menu (#16 stops
		// the game drawing that one). what it asks of the game goes through
		// the engine bridge.
		require_ui( feature_t::main_menu, menu::MenuScreen::document, []( Client& client ) {
			menu::menu_actions_t actions{ };
			actions.m_context = &client;
			// Continue starts the chamber in challenge mode, a session whose
			// chamber list is the browser's (#988).
			actions.m_resume = []( void* context, const char* map ) {
				auto& client = *static_cast< Client* >( context );
				client.m_cm_finish.set_chamber_list( cm::chamber_list_t::browser );
				return client.play_chamber( map );
			};
			// every screen but Practice starts sessions that go back to the browser.
			actions.m_open = []( void* context, const char* screen ) {
				auto& client = *static_cast< Client* >( context );
				if( std::strcmp( screen, practice::PracticeScreen::screen_id ) != 0 )
					client.m_cm_finish.set_chamber_list( cm::chamber_list_t::browser );
				if( std::strcmp( screen, settings::SettingsScreen::screen_id ) == 0 )
					return client.feature_active( feature_t::settings_screen ) && client.m_settings.open( );
				if( std::strcmp( screen, cm::CmScreen::screen_id ) == 0 )
					return client.m_cm.open( );
				if( std::strcmp( screen, fullgame::FullgameScreen::screen_id ) == 0 )
					return client.m_fullgame_menu.open( );
				if( std::strcmp( screen, practice::PracticeScreen::screen_id ) == 0 )
					return client.m_practice.open( );
				if( std::strcmp( screen, demos::DemosScreen::screen_id ) == 0 )
					return client.m_demos_screen.open( );
				if( std::strcmp( screen, coop_lobby::CoopLobbyScreen::screen_id ) == 0 )
					return client.feature_active( feature_t::coop_lobby ) && client.m_coop_lobby.open( );

				return false;
			};
			actions.m_set_mode = member_callback< &Client::set_mode >;
			actions.m_quit     = member_callback< &Client::quit_game >;
			// Continue's WR and gap: what the boards know, else their cache.
			actions.m_world_record = []( void* context, const char* map, std::int32_t& ticks ) {
				cm::board_entry_t entry{ no_time, 0 };
				if( !static_cast< Client* >( context )->m_boards.peek( map, entry ) )
					return false;

				ticks = entry.m_world_record_ticks;
				return true;
			};
			actions.m_board_revision = member_callback< &Client::m_boards, &boards::Boards::revision >;
			actions.m_board_pending  = []( void* context, const char* map ) {
                return static_cast< Client* >( context )->m_boards.pending( map );
			};
			// a Recent PBs row opens the challenge mode browser at its chamber (#877).
			actions.m_open_chamber = []( void* context, const char* map ) {
				auto&              client = *static_cast< Client* >( context );
				const std::int32_t index  = cm::map_index( map );
				client.m_cm_finish.set_chamber_list( cm::chamber_list_t::browser );
				if( index < 0 || !client.m_cm.open( ) )
					return false;

				client.m_cm.select_chapter( cm::chapter_of( map ) );
				client.m_cm.select_chamber( index );
				return true;
			};
			// a status item opens Settings at its row, as the search finds it (#877).
			actions.m_open_setting = []( void* context, const char* label ) {
				auto& client = *static_cast< Client* >( context );
				if( !client.feature_active( feature_t::settings_screen ) || !client.m_settings.open( ) )
					return false;

				client.m_settings.set_query( label );
				const settings::search_result_t* first = client.m_settings.search( ).first_match( );
				if( first && client.m_settings.open_result( static_cast< std::size_t >( first->m_index ) ) )
					return true;

				client.m_settings.end_search( );
				return true;
			};

			menu::MenuScreen::sources_t sources{ };
			sources.m_ui      = &client.m_ui;
			sources.m_store   = &client.m_store;
			sources.m_config  = &client.m_config;
			sources.m_events  = &client.m_events;
			sources.m_actions = actions;
			// a friend's coop invite (#816), kept by the coop lobby.
			sources.m_invite_card = &client.m_coop_lobby.invite_card( );
			return client.m_menu.install( sources );
		} );

		// the challenge mode browser opens from the menu and follows its row.
		// Play starts the chamber the way Continue does, in Run mode (#1485); Practice switches
		// the mode first, visibly. the boards fill WR, gap, rank and the
		// Board tab; Watch PB demo and a board run's Watch play through the
		// browser's watch flow, which opens the browser again at the end.
		if( !feature_available( feature_t::main_menu ) )
			return;

		// a session's chamber list (#988): the Practice screen at its chamber
		// for one started there, else the browser.
		static constexpr auto open_chamber_list = []( void* context, cm::chamber_list_t list, const char* map ) {
			auto& client = *static_cast< Client* >( context );
			if( list == cm::chamber_list_t::practice && client.m_practice.open_at( map ) )
				return true;

			return client.m_cm.open( );
		};
		// back from a demo: the browser, or the list of the session whose
		// finish panel played it.
		m_cm_watch.install( { &m_events, member_callback< &Client::play_demo >,
		                      []( void* context ) {
			                      auto&              client = *static_cast< Client* >( context );
			                      const std::int32_t index  = client.m_cm_finish.view( ).m_index;
			                      open_chamber_list( context, client.m_cm_finish.take_watch_list( ), index >= 0 ? cm_maps[ index ].m_file : nullptr );
		                      },
		                      this, member_callback< &Client::m_engine, &EngineBridge::demo_ends > } );
		// the controls show over any demo.
		boards::PlaybackControls::sources_t playback_sources{ };
		playback_sources.m_ui      = &m_ui;
		playback_sources.m_events  = &m_events;
		playback_sources.m_hud     = feature_available( feature_t::hud ) ? &m_hud.registry( ) : nullptr;
		playback_sources.m_context = this;
		playback_sources.m_command = member_callback< &Client::run_command >;
		// they wait for a demo's start to be aligned (#545), and open at its tick.
		playback_sources.m_starting        = member_callback< &Client::m_demo_start, &demos::DemoStart::starting >;
		playback_sources.m_demo_tick       = member_callback< &Client::m_demo_start_engine, &demos::EngineStartFix::playback_tick >;
		playback_sources.m_seek_parity     = member_callback< &Client::m_demo_start, &demos::DemoStart::seek_parity >;
		playback_sources.m_jumping         = member_callback< &Client::m_demo_start, &demos::DemoStart::jump >;
		playback_sources.m_other_side      = member_callback< &Client::m_boards, &boards::Boards::other_side >;
		playback_sources.m_switch_side     = member_callback< &Client::m_boards, &boards::Boards::switch_side >;
		playback_sources.m_boards_revision = member_callback< &Client::m_boards, &boards::Boards::revision >;
		playback_sources.m_demo_ends       = member_callback< &Client::m_engine, &EngineBridge::demo_ends >;
		// a fullgame run's demos from the board: its maps, splits and jumps (#1486).
		playback_sources.m_list = []( void* context, boards::list_demo_t* demos, std::size_t capacity, std::size_t& current ) -> std::size_t {
			auto&                           client = *static_cast< Client* >( context );
			const boards::DemoWatch&        watch  = client.m_fullgame_menu.watch( );
			const fullgame::Timer&          timer  = client.m_fullgame;
			const fullgame::watch_bounds_t& bounds = timer.watched_bounds( );
			if( !watch.waiting( ) || !timer.watching( ) || watch.list_size( ) != bounds.m_times.size( ) )
				return 0;
			const std::size_t count = std::min( capacity, bounds.m_times.size( ) );
			for( std::size_t demo = 0; demo < count; ++demo ) {
				fullgame::map_split_name( bounds.m_times[ demo ].m_map.c_str( ), demos[ demo ].m_map, sizeof( demos[ demo ].m_map ) );
				demos[ demo ].m_ticks = bounds.m_times[ demo ].m_ticks;
				demos[ demo ].m_split = timer.watched_split( demo );
			}
			current = watch.list_index( );
			return count;
		};
		playback_sources.m_list_play = []( void* context, std::size_t index ) {
			return static_cast< Client* >( context )->m_fullgame_menu.watch( ).jump( index );
		};
		require( m_playback.install( playback_sources ), "the playback controls couldn't start: the UI refused their document or data" );

		static constexpr auto start_partner = []( void* context, const char* map ) {
			return static_cast< Client* >( context )->start_partner( map );
		};
		// offered in run mode too: starting it switches to practice.
		static constexpr auto partner_offered = []( void* context ) {
			const auto& client = *static_cast< const Client* >( context );
			return client.m_recorded_partner.installed( ) && client.feature_available( feature_t::recorded_partner ) && client.feature( feature_t::recorded_partner ) != 0;
		};

		// every screen's Play (the challenge mode browser's and the Full game
		// screen's) starts in Run mode, whatever the mode was, through the
		// mode switch with its coop check and the badge (#1485); Practice
		// switches to practice mode, and Continue keeps the mode.
		static constexpr auto play_in_run_mode = []( void* context ) {
			static_cast< Client* >( context )->set_mode( run_mode_t::run );
		};

		cm::cm_actions_t cm_actions{ };
		cm_actions.m_context  = this;
		cm_actions.m_run_mode = play_in_run_mode;
		// a chamber started here comes back here (#988).
		cm_actions.m_play = []( void* context, const char* map ) {
			auto& client = *static_cast< Client* >( context );
			client.m_cm_finish.set_chamber_list( cm::chamber_list_t::browser );
			return client.play_chamber( map );
		};
		cm_actions.m_practice = []( void* context, const char* map ) {
			auto& client = *static_cast< Client* >( context );
			client.m_cm_finish.set_chamber_list( cm::chamber_list_t::browser );
			client.set_mode( run_mode_t::practice );
			return client.play_chamber( map );
		};
		cm_actions.m_partner = []( void* context ) {
			const auto& client = *static_cast< const Client* >( context );
			return cm::coop_partner_ready( client.m_game_state.m_coop_role, client.m_engine.coop_partner( ) );
		};
		// without a partner, the coop lobby hosts the chamber; the map
		// starts from there, as a coop session (#143).
		cm_actions.m_coop_lobby = []( void* context, const char* map, bool practice ) {
			auto& client = *static_cast< Client* >( context );
			if( !client.feature_active( feature_t::coop_lobby ) )
				return false;
			client.m_cm_finish.set_chamber_list( cm::chamber_list_t::browser );
			if( practice ) {
				if( !client.m_coop_lobby.open( map ) )
					return false;
				client.set_mode( run_mode_t::practice );
				return true;
			}
			// the chamber hosted for a Run-mode attempt: the check may come first (#934).
			return client.m_preflight.start( { []( void* context, const char* target, const char* ) {
				                                  return static_cast< Client* >( context )->m_coop_lobby.open( target );
			                                  },
			                                   context,
			                                   map,
			                                   nullptr } );
		};
		cm_actions.m_feature = []( void* context, feature_t which, bool& available ) {
			const auto& client = *static_cast< const Client* >( context );
			available          = client.feature_available( which );
			return client.feature( which );
		};
		cm_actions.m_set_feature = member_callback< &Client::set_feature >;
		// the faster of the board's PB demo and the local one (#718).
		cm_actions.m_watch = []( void* context, const char* map ) {
			auto& client = *static_cast< Client* >( context );
			if( client.m_boards.downloading( ) ) {
				client.m_ui.toast( "Another demo is still downloading", toast_t::info );
				return true;
			}

			demo_t     local{ };
			const bool known = client.local_pb( map, local );
			if( client.feature_active( feature_t::leaderboards ) && client.m_boards.watch_own( map, known ? local.m_ticks : no_time ) ) {
				client.m_ui.toast( "Getting your PB's demo from the boards", toast_t::info );
				return true;
			}

			return known && client.play_local_pb( map );
		};
		cm_actions.m_board       = member_callback< &Client::m_boards, &boards::Boards::lookup >;
		cm_actions.m_board_panel = []( void* context, const char* map, boards::board_panel_t& panel ) {
			Client& client = *static_cast< Client* >( context );
			client.m_boards.panel( map, panel, client.m_timer.comparison( ) );
		};
		// a board run becomes what the timer's splits compare against.
		cm_actions.m_compare_run = []( void* context, const char* map, std::int32_t row ) {
			Client& client = *static_cast< Client* >( context );
			if( !client.m_boards.compare( map, row ) )
				return false;

			client.m_timer.set_comparison( timer::comparison_t::board_run );
			return true;
		};
		cm_actions.m_watch_run       = member_callback< &Client::m_boards, &boards::Boards::watch >;
		cm_actions.m_watch_video     = member_callback< &Client::m_boards, &boards::Boards::watch_video >;
		cm_actions.m_cancel_download = member_callback< &Client::m_boards, &boards::Boards::cancel_download >;
		cm_actions.m_board_revision  = member_callback< &Client::m_boards, &boards::Boards::revision >;
		cm_actions.m_board_history   = member_callback< &Client::m_boards, &boards::Boards::history >;
		cm_actions.m_board_pending   = member_callback< &Client::m_boards, &boards::Boards::pending >;
		cm_actions.m_board_hold      = member_callback< &Client::m_boards, &boards::Boards::hold >;
		// Practice with this partner on a board (#857), with the player whose
		// demo it is as the partner (#1100): their run becomes the chosen
		// one, which the partner plays and the timer compares against, as
		// Compare makes it, and the player plays the other robot.
		cm_actions.m_partner_ready = []( void* context, const char* map, std::int64_t demo ) {
			robot_t robot{ };
			switch( static_cast< Client* >( context )->m_boards.demo_robot( map, demo, robot ) ) {
			case boards::run_status_t::ready:
				return cm::partner_ready_t::ready;
			case boards::run_status_t::downloading:
				return cm::partner_ready_t::waiting;
			default:
				return cm::partner_ready_t::failed;
			}
		};
		cm_actions.m_practice_partner = []( void* context, const char* map, std::int64_t demo ) {
			Client& client = *static_cast< Client* >( context );
			robot_t partner{ };
			if( client.m_boards.demo_robot( map, demo, partner ) != boards::run_status_t::ready || !client.m_boards.compare_demo( map, demo ) )
				return false;

			client.m_timer.set_comparison( timer::comparison_t::board_run );
			client.m_recorded_partner.set_player_robot( partner == robot_t::blue ? robot_t::orange : robot_t::blue );
			console_detail( "[p2sr] board: practice with the %s player of demo %lld on %s\n", partner == robot_t::blue ? "blue" : "orange", static_cast< long long >( demo ), map );
			client.m_cm_finish.set_chamber_list( cm::chamber_list_t::browser );
			return start_partner( context, map );
		};
		cm_actions.m_partner_offered = partner_offered;
		cm_actions.m_avatar          = member_callback< &Client::m_match_lobby, &MatchLobby::avatar >;
		// without the boards the browser keeps its own panel only.
		if( !feature_available( feature_t::leaderboards ) ) {
			cm_actions.m_board_panel      = nullptr;
			cm_actions.m_compare_run      = nullptr;
			cm_actions.m_partner_ready    = nullptr;
			cm_actions.m_practice_partner = nullptr;
		}

		cm::CmScreen::sources_t cm_sources{ };
		cm_sources.m_ui       = &m_ui;
		cm_sources.m_store    = &m_store;
		cm_sources.m_config   = &m_config;
		cm_sources.m_events   = &m_events;
		cm_sources.m_attempts = &m_attempts;
		cm_sources.m_actions  = cm_actions;
		require( m_cm.install( cm_sources ), "the challenge mode browser couldn't start: the UI refused its document or data" );

		// the run-finished panel (#326) replaces the stock scoreboard,
		// which hide_cm_popup keeps closed: it opens at each challenge
		// mode finish while that row is active (finish_opened).

		cm::finish_actions_t finish_actions{ };
		finish_actions.m_context = this;
		finish_actions.m_restart = []( void* context ) {
			return static_cast< Client* >( context )->request_restart( );
		};
		// Next chamber passes the menu, which ends a recorded-partner
		// session; the next chamber carries it on (#854). the session keeps
		// its chamber list, though the browser's Play marks its own (#988).
		finish_actions.m_next = []( void* context, const char* map ) {
			auto& client = *static_cast< Client* >( context );
			if( client.m_recorded_partner.left_to_menu( ) )
				return start_partner( context, map );

			const cm::chamber_list_t list    = client.m_cm_finish.chamber_list( );
			const bool               started = client.m_cm.play_map( map );
			client.m_cm_finish.set_chamber_list( list );
			return started;
		};
		finish_actions.m_leave = member_callback< &Client::leave_map >;
		// the attempt's demo, filed at the finish (#350), through the
		// browser's watch flow, which opens the session's list at the end;
		// the panel asks from the menu, the map left (#426).
		finish_actions.m_watch = []( void* context, const char* title ) {
			auto&             client = *static_cast< Client* >( context );
			const std::string path   = client.m_demos.finished_demo( );
			if( path.empty( ) )
				return false;

			// its move into the demos folder lands first.
			client.m_demos.flush( );
			const bool played = client.m_cm_watch.play( path.c_str( ), title );
			if( played )
				console_detail( "[p2sr] run finished: watch demo plays: %s\n", path.c_str( ) );
			else
				console_print( "[p2sr] run finished: watch demo couldn't play: %s\n", path.c_str( ) );
			return played;
		};
		// the stock scoreboard pauses the game: its leaderboard_open runs
		// gameui_activate, and the GameUI's activation sends setpause
		// nomsg (docs/re/frontend.md). the panel does the same, and the
		// pause takeover keeps any menu from opening over it; without the
		// takeover the stock in-game menu would, so the game runs on.
		// gameui_hide, the stock Resume, ends it after Restart, Watch
		// demo and Esc; Next and Back leave the map, which ends it.
		finish_actions.m_pause = []( void* context ) {
			auto& client = *static_cast< Client* >( context );
			return client.m_pause_takeover.hooked( ) && client.run_command( "gameui_activate" );
		};
		finish_actions.m_resume      = member_callback< &Client::resume_game >;
		finish_actions.m_paused      = member_callback< &Client::m_pause_takeover, &PauseTakeover::game_ui_visible >;
		finish_actions.m_watch_board = member_callback< &Client::m_boards, &boards::Boards::watch_demo >;
		finish_actions.m_comparison  = member_callback< &Client::m_timer, &timer::Timer::comparison_splits >;
		finish_actions.m_friend_ids  = member_callback< &Client::m_match_lobby, &MatchLobby::friend_ids >;
		finish_actions.m_avatar      = member_callback< &Client::m_match_lobby, &MatchLobby::avatar >;
		require( m_cm_finish.install( { &m_ui, &m_events, finish_actions, &m_store, m_cm.actions( ), &m_boards, &m_config } ) &&
		             m_events.add_listener< timer_finish_event_t >(
		                 []( void* context, const timer_finish_event_t& event ) {
			                 if( event.m_timer == timer_kind_t::challenge_mode )
				                 static_cast< Client* >( context )->finish_opened( );
		                 },
		                 this ),
		         "the run-finished panel couldn't start: the UI refused its document or data" );

		// the Fullgame and Practice screens follow the menu's row too. Play
		// starts the category's run in Run mode (#1485) from its start: its first map, out of
		// challenge mode, so the fullgame timer's start rule fires, or a
		// run save in the client folder's saves/ (#398), which the save redirect
		// serves; Practice switches to practice mode first. Both end the
		// fullgame run going as a reset (#490). Continue loads the game's
		// newest save; the game's save folder is only read. Saves load out
		// of challenge mode (fullgame::load_line, #490). A
		// coop category's map is a campaign run (#390): the host of a session
		// with its partner there starts it at once, its online session
		// switched to the campaign first (else a coop_challenge session
		// would load it in challenge mode); without a partner the coop
		// lobby hosts the campaign on it.
		fullgame::FullgameScreen::sources_t fullgame_sources{ };
		fullgame_sources.m_ui     = &m_ui;
		fullgame_sources.m_store  = &m_store;
		fullgame_sources.m_config = &m_config;
		fullgame_sources.m_events = &m_events;
		m_saves_folder            = folder_of( os::executable_path( ) ) + "/portal2/SAVE";
		fullgame_sources.m_saves  = m_saves_folder.c_str( );
		fullgame_sources.m_timer  = &m_fullgame;
		// in Run mode each start goes through the pre-run check, which may
		// hold it first (#934); Practice switches the mode before, so it
		// never does.
		static constexpr auto start_run = []( void* context, const char* map, const char* ) {
			return static_cast< Client* >( context )->start_map( map, false );
		};
		static constexpr auto load_run = []( void* context, const char* save, const char* ) {
			char command[ 96 ];
			return fullgame::load_line( save, command, sizeof( command ) ) && static_cast< Client* >( context )->run_command( command );
		};
		static constexpr auto coop_run = []( void* context, const char* map, const char* category ) {
			auto& client = *static_cast< Client* >( context );
			if( cm::coop_partner_ready( client.m_game_state.m_coop_role, client.m_engine.coop_partner( ) ) ) {
				if( client.m_match_lobby.state( ).m_role == lobby_role_t::host )
					client.m_match_lobby.host( map, lobby_mode_t::campaign );
				return client.start_map( map, false );
			}
			return client.feature_active( feature_t::coop_lobby ) && client.m_coop_lobby.open( map, category );
		};
		static constexpr auto solo_coop_run = []( void* context, const char* map, const char* ) {
			return static_cast< Client* >( context )->start_solo_coop( map );
		};
		fullgame_sources.m_actions = { []( void* context, const char* map, bool practice ) {
			                              auto& client = *static_cast< Client* >( context );
			                              if( practice )
				                              client.set_mode( run_mode_t::practice );
			                              return client.m_preflight.start( { start_run, context, map, nullptr } );
		                              },
		                               []( void* context, const char* save, bool practice ) {
			                               auto& client = *static_cast< Client* >( context );
			                               if( practice )
				                               client.set_mode( run_mode_t::practice );
			                               return client.m_preflight.start( { load_run, context, save, nullptr } );
		                               },
		                               []( void* context, const char* map, const char* category, bool practice ) {
			                               auto& client = *static_cast< Client* >( context );
			                               if( !practice )
				                               return client.m_preflight.start( { coop_run, context, map, category } );
			                               if( !coop_run( context, map, category ) )
				                               return false;
			                               client.set_mode( run_mode_t::practice );
			                               return true;
		                               },
		                               this };

		fullgame_sources.m_actions.m_run_mode = play_in_run_mode;

		// Solo Co-op (#401): a splitscreen game of its own on the category's map.
		fullgame_sources.m_actions.m_splitscreen = []( void* context, const char* map, bool practice ) {
			auto& client = *static_cast< Client* >( context );
			if( !cm::coop_map( map ) )
				return false;
			if( practice )
				client.set_mode( run_mode_t::practice );
			return client.m_preflight.start( { solo_coop_run, context, map, nullptr } );
		};

		// the Board tab (#1426): speedrun.com's fullgame boards, cached in
		// the user data folder; a run's demos play through the client's
		// playback, and the screen comes back after them. The recorded
		// partner's actions come with the partner screen (RP7).
		fullgame_sources.m_user_data           = m_user_data.c_str( );
		fullgame_sources.m_user_agent          = user_agent( );
		fullgame_sources.m_game_root           = &Client::game_root;
		fullgame_sources.m_actions.m_play_demo = member_callback< &Client::play_demo >;
		fullgame_sources.m_actions.m_demo_ends = member_callback< &Client::m_engine, &EngineBridge::demo_ends >;
		fullgame_sources.m_actions.m_demo_tick = member_callback< &Client::m_demo_start_engine, &demos::EngineStartFix::playback_tick >;
		fullgame_sources.m_actions.m_open_url  = []( void*, const char* url ) {
            return os::open_url( url );
		};

		// the bundled run saves (#398); the screen keeps its own copy.
		const std::string run_saves  = run_saves_folder( );
		fullgame_sources.m_run_saves = run_saves.c_str( );
		require( m_fullgame_menu.install( fullgame_sources ), "the Fullgame screen couldn't start: the UI refused its document or data" );

		practice::PracticeScreen::sources_t practice_sources{ };
		practice_sources.m_ui     = &m_ui;
		practice_sources.m_config = &m_config;
		practice_sources.m_events = &m_events;
		// a coop map outside a coop session starts as Solo Co-op (#770), in
		// challenge mode when the screen's switch is on (#833).
		// its sessions go back to it (#988).
		static constexpr auto start_practice = []( void* context, const char* map, bool challenge ) {
			auto& client = *static_cast< Client* >( context );
			client.m_cm_finish.set_chamber_list( cm::chamber_list_t::practice );
			client.set_mode( run_mode_t::practice );
			client.m_recorded_partner.stop( );
			if( cm::practice_solo_coop( map, client.m_game_state.m_coop_role ) )
				return client.start_solo_coop( map, challenge );
			return client.start_map( map, challenge );
		};
		practice_sources.m_actions = { start_practice, this };
		// Edit triggers starts the map the same way, then opens its trigger editor (#877).
		practice_sources.m_actions.m_edit_triggers = []( void* context, const char* map, bool challenge ) {
			auto& client = *static_cast< Client* >( context );
			copy_text( client.m_edit_triggers_map, map );
			if( start_practice( context, map, challenge ) )
				return true;

			client.m_edit_triggers_map[ 0 ] = '\0';
			return false;
		};
		// with a recorded partner, a session that follows its chamber changes (#854).
		practice_sources.m_actions.m_start_partner = []( void* context, const char* map ) {
			static_cast< Client* >( context )->m_cm_finish.set_chamber_list( cm::chamber_list_t::practice );
			return start_partner( context, map );
		};
		practice_sources.m_actions.m_partner_offered = partner_offered;
		// the card shows the run the partner would play (#857): the Board
		// tab's chosen run, else the WR, and its partner's demo.
		practice_sources.m_actions.m_partner_run = []( void* context, const char* map, practice::partner_run_t& run ) {
			auto&              client = *static_cast< Client* >( context );
			timer::board_run_t board{ };
			run.m_player = client.m_recorded_partner.player_robot( );
			run.m_demo   = client.m_recorded_partner.demo( map );
			if( client.m_boards.board_run( map, timer::comparison_t::board_run, board ) ) {
				run.m_ticks = board.m_ticks;
				copy_text( run.m_runners, board.m_label );
			}
		};
		practice_sources.m_actions.m_set_player_robot = member_callback< &Client::m_recorded_partner, &recorded_partner::RecordedPartner::set_player_robot >;
		practice_sources.m_actions.m_retry_partner    = member_callback< &Client::m_boards, &boards::Boards::retry_partner_demo >;
		practice_sources.m_actions.m_partner_revision = []( void* context ) {
			const auto& client = *static_cast< const Client* >( context );
			return client.m_boards.revision( ) + client.m_boards.runs_revision( );
		};
		require( m_practice.install( practice_sources ), "the Practice screen couldn't start: the UI refused its document or data" );

		// the Demos screen lists the demo index; Play goes through the
		// bridge's play_demo (an absolute path into user data) with the
		// playback controls, Delete through Demos, which forgets the row
		// and removes the file on its worker, and Open folder through the
		// system's file manager.
		demos::DemosScreen::sources_t demos_sources{ };
		demos_sources.m_ui      = &m_ui;
		demos_sources.m_store   = &m_store;
		demos_sources.m_events  = &m_events;
		demos_sources.m_folder  = m_demo_folder.c_str( );
		demos_sources.m_actions = { member_callback< &Client::play_demo >, member_callback< &Client::m_demos, &demos::Demos::delete_demo >,
		                            []( void*, const char* folder ) {
			                            return os::open_folder( folder );
		                            },
		                            this };
		require( m_demos_screen.install( demos_sources ), "the Demos screen couldn't start: the UI refused its document or data" );
	}

	// the controls learn the demo's title and length before it plays, and
	// the timer a challenge mode demo's run (#530) once its start is
	// aligned (#545).
	bool Client::play_demo( const char* path, const char* title ) {
		m_playback.set_demo( path, title );
		const std::string file   = demos::even_demo( path, m_user_data + "/demo_cache" );
		const bool        played = m_engine.play_demo( file.c_str( ) );
		if( played ) {
			m_demo_start.play( path );
			m_demo_values.read( file );
		}

		return played;
	}

	// the newest PB demo of a chamber in the demo index.
	bool Client::local_pb( const char* map, demo_t& pb ) const {
		std::vector< demo_t > found( 64 );
		const std::size_t     count = m_store.demos( map, found.data( ), found.size( ) );
		for( std::size_t index = 0; index < count; ++index ) {
			// a fullgame run's PB demos (in their run's folder) are no chamber's.
			if( found[ index ].m_pb && !std::strchr( found[ index ].m_file, '/' ) ) {
				pb = found[ index ];
				return true;
			}
		}

		return false;
	}

	bool Client::play_local_pb( const char* map ) {
		demo_t demo{ };
		if( !local_pb( map, demo ) )
			return false;

		char            time[ 24 ];
		char            title[ 128 ];
		const cm_map_t* chamber = find_cm_map( map );
		timer::format_time( demo.m_ticks, time, sizeof( time ) );
		std::snprintf( title, sizeof( title ), "%s \xC2\xB7 your PB on this computer \xC2\xB7 %s", chamber ? chamber->m_name : map, time );
		return m_cm_watch.play( ( m_demo_folder + "/" + demo.m_file ).c_str( ), title );
	}

	// the same run from its coop partner's side, on from the same moment: the
	// controls, the timer and the browser behind them stay with the run.
	bool Client::switch_demo( const char* path, const char* title ) {
		std::vector< demos::server_tick_t > ticks;
		demos::read_server_ticks_file( path, ticks );
		const std::int32_t tick = demos::demo_tick_at( ticks, m_game_state.m_tick );
		if( tick < 0 )
			return false;

		const std::string file = demos::even_demo( path, m_user_data + "/demo_cache" );
		if( !m_engine.play_demo( file.c_str( ) ) )
			return false;

		m_demo_values.read( file );
		m_cm_watch.keep( );
		m_playback.switch_demo( path, title, tick );
		return true;
	}

}

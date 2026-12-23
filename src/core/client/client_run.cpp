#include "client.h"

#include "callback.h"
#include "clock.h"
#include "cm_maps.h"
#include "console.h"
#include "core_start.h"
#include "game_maps.h"
#include "loading/instant_launch.h"
#include "game_options/held_keys.h"
#include "game_options/old_keys.h"
#include "run/rules.h"
#include "settings/settings_keys.h"
#include "shell.h"
#include "text.h"
#include "update_check/semver.h"
#include "version.h"

#include <array>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <system_error>

namespace p2sr {

	// the engine's memory has to be in the arena from its first allocation:
	// the hooks go in now, before the game is loaded, or not at all this run.
	// only in a start asked for them, by Practice mode's restart or the boot
	// step's question after one: a session with them is never
	// legal, so a default start has none of their hooks, and no savestates.
	void Client::install_instant_savestates( ) {
		// the tests' clients run in a process that never loads the game.
		if( this != &g_client ) {
			if( m_instant_start )
				m_instant_problem = "they need the game";
			return;
		}

		char       error[ 160 ];
		const bool installed = m_instant_start && savestates::install_early( error, sizeof( error ) );
		// anything it hooked stays for the session, even after a failure.
		m_instant_session = m_instant_start && savestates::early_state( ).m_attempted;
		// the next start through the boot step asks after a game with them,
		// and only then.
		if( !game_restart::mark_instant( m_user_data, m_instant_session ) )
			early_log( "[p2sr] instant savestates: the next start can't know this one's: the user data folder couldn't "
			           "be written" );
		if( installed || !m_instant_start )
			return;

		m_instant_problem = std::string{ "instant savestates couldn't start: " } + error;
		require( feature_t::savestates, false, ( "savestates unavailable: " + m_instant_problem ).c_str( ) );
	}

	void Client::install_run( ) {
		// what keeps an attempt or a run from counting: run mode's badge,
		// which remembers the game's settings for the run going on. without
		// run mode nothing vouches for it.
		constexpr auto not_legal = []( void* context ) {
			const run_mode::RunMode& run_mode = static_cast< const Client* >( context )->m_run_mode;
			return run_mode.installed( ) ? run_mode::counting_reasons( run_mode.badge( ).m_reasons )
			                             : 1u << static_cast< std::uint32_t >( run_mode::reason_t::game_unknown );
		};

		// a demo the client plays counts as started once its start is
		// aligned. its frame listener goes before the timer's, so the
		// watched run's timer bases on the frame the alignment ends.
		m_demo_start_engine.connect( &m_engine );
		demos::demo_start_sources_t start_sources{ &m_events, &m_demo_start_engine,
		                                           member_callback< &Client::m_watched_run, &demos::WatchedRun::watch >,
		                                           this };
		require( m_demo_start.install( start_sources ),
		         "demos start without alignment: no room for their event listener" );

		// this session's attempt stats count the timer's attempts as it ends them.
		require( m_attempts.install( { &m_events, &m_timer } ),
		         "session attempt stats unavailable: no room for their event listeners" );

		// the challenge mode timer follows the bridge's cm_timer events and
		// records each attempt with its splits in the store. its splits
		// compare against what timer_compare picks; a board run (the WR or
		// the run chosen on the Board tab) comes from what the boards
		// (installed later) know when an attempt starts, and again whenever
		// its splits or path arrive.
		timer::timer_sources_t timer_sources{ &m_events, &m_store, nullptr };
		timer_sources.m_config         = &m_config;
		timer_sources.m_triggers       = &m_triggers;
		timer_sources.m_board_run      = member_callback< &Client::m_boards, &boards::Boards::board_run >;
		timer_sources.m_view_board_run = member_callback< &Client::m_boards, &boards::Boards::view_run >;
		timer_sources.m_board_revision = member_callback< &Client::m_boards, &boards::Boards::runs_revision >;
		// an attempt counts only while run mode's badge is legal.
		timer_sources.m_not_legal = not_legal;
		timer_sources.m_context   = this;
		require( feature_t::cm_timer, m_timer.install( timer_sources ),
		         "cm_timer couldn't start: no room for its event listeners" );
		// a challenge mode demo the client plays shows its run on the timer:
		// read from the file, never stored.
		require( m_watched_run.install( { &m_timer, &m_store, m_demo_folder, m_user_data, &Client::game_root,
		                                  member_callback< &Client::m_boards, &boards::Boards::watched_run >, this } ),
		         "watched demos' runs unavailable: no timer" );

		// the game's own leaderboard upload runs only for a finish that
		// counts, and never in test mode. not a row: it can't be
		// switched off. found out on the game thread: when the upload can't
		// be guarded, p2sr_status and the run-finished panel say so.
		LeaderboardGuard::sources_t guard_sources{ };
		guard_sources.m_events  = &m_events;
		guard_sources.m_context = this;
		guard_sources.m_allowed = []( void* context, const char*& why ) {
			return cm::may_upload( static_cast< const Client* >( context )->upload_check( ), why );
		};
		guard_sources.m_failed = []( void* context, const char* why ) {
			static_cast< Client* >( context )->m_errors.emplace_back( std::string{ "leaderboard guard: " } + why );
		};
		// on an OS without its signature it stays off,
		// which p2sr_status and the panel already say.
		if( LeaderboardGuard::supported( ) )
			m_leaderboard_guard.install( guard_sources );
		// p2sr_restart always works (a game bind runs it); the row
		// switches auto-restart.
		// it listens after the timer, so the timer has loaded the PB at a start.
		// out of challenge mode it resets the fullgame run and starts
		// the category as the Fullgame screen's Play does, in the mode the
		// player is in: a run save from the client folder's saves/,
		// loaded out of challenge mode, or the first map (start_map, which keeps a coop partner).
		restart::restart_sources_t restart_sources{
		    &m_events,
		    &m_config,
		    &m_timer,
		    &m_game_state,
		    member_callback< &Client::run_command >,
		    this,
		    &console_print_line,
		    nullptr,
		    &m_fullgame,
		    { []( void* context, const char* save ) {
			     std::error_code error;
			     if( !std::filesystem::is_regular_file(
			             std::filesystem::u8path( run_saves_folder( ) ) / ( std::string{ save } + ".sav" ), error ) )
				     return false;
			     char command[ 96 ];
			     return fullgame::load_line( save, command, sizeof( command ) ) &&
			            static_cast< Client* >( context )->run_command( command );
		     },
		      []( void* context, const char* map ) {
			      return static_cast< Client* >( context )->start_map( map, false );
		      },
		      this,
		      // a coop run's progress reset, as the coop lobby's.
		      { member_callback< &Client::run_command >,
		        member_callback< &Client::m_engine, &EngineBridge::set_server_global >, this } },
		};
		// and what says that it arrived, before the course starts.
		restart_sources.m_reset.m_coop_wait = {
		    &coop_progress, member_callback< &Client::m_coop_link, &coop::Link::send_reset >,
		    member_callback< &Client::m_coop_link, &coop::Link::reset_confirmed >, this };
		restart_sources.m_reset.m_partner = member_callback< &Client::m_engine, &EngineBridge::coop_partner >;

		restart_sources.m_mode         = member_callback< &Client::mode >;
		restart_sources.m_mode_context = this;
		// a coop guest's run reset is asked of the host's client.
		restart_sources.m_ask_host    = member_callback< &Client::m_coop_link, &coop::Link::request_restart >;
		restart_sources.m_ask_context = this;
		restart_sources.m_toast       = []( void* context, const char* text ) {
            static_cast< Client* >( context )->m_ui.toast( text, toast_t::info );
		};
		restart_sources.m_toast_context = this;
		require( feature_t::auto_restart, m_restart.install( restart_sources ),
		         "restart unavailable: its settings or listeners couldn't be added" );

		// Solo Co-op's Switch robot key: the facts it asks about are
		// the client's, the release is the engine bridge's.
		coop::robot_switch_sources_t robot_sources{ };
		robot_sources.m_events      = &m_events;
		robot_sources.m_run         = member_callback< &Client::run_command >;
		robot_sources.m_context     = this;
		robot_sources.m_splitscreen = []( void* context ) {
			const auto& client = *static_cast< const Client* >( context );
			return client.m_game_state.m_map[ 0 ] && cm::coop_map( client.m_game_state.m_map ) &&
			       client.m_engine.coop_partner( ) == coop_partner_t::splitscreen;
		};
		robot_sources.m_solo_category = []( void* context ) {
			return static_cast< const Client* >( context )->m_fullgame.category( ).m_session ==
			       fullgame::session_t::splitscreen;
		};
		robot_sources.m_mode   = []( void* context ) { return static_cast< const Client* >( context )->m_mode; };
		robot_sources.m_cheats = []( void* context ) {
			const con_var_t* cheats = static_cast< const Client* >( context )->m_engine.find_variable( "sv_cheats" );
			return cheats && cheats->value_integer( ) != 0;
		};
		robot_sources.m_release = []( void* context ) {
			auto& client = *static_cast< Client* >( context );
			client.m_engine.release_buttons( );
			client.m_remote_view.reapply( );
		};
		robot_sources.m_print = &console_print_line;
		require( m_robot_switch.install( robot_sources ),
		         "the Switch robot key couldn't start: no room for its event listener" );

		// co-op's partner view kept open: held through the console,
		// let go of during demo playback.
		coop::remote_view_sources_t view_sources{ };
		view_sources.m_events  = &m_events;
		view_sources.m_config  = &m_config;
		view_sources.m_run     = member_callback< &Client::run_command >;
		view_sources.m_context = this;
		view_sources.m_demo    = []( void* context ) {
            return static_cast< const Client* >( context )->m_game_state.m_demo_playback;
		};
		require( m_remote_view.install( view_sources ),
		         "the Always show partner's view row couldn't start: its setting or listeners couldn't be added" );

		// a recorded partner for a coop map: the boards' demo of the
		// partner's side, the engine's command source and teleport for it.
		recorded_partner::sources_t partner_sources{ };
		partner_sources.m_events = &m_events;
		partner_sources.m_config = &m_config;
		partner_sources.m_demo   = []( void* context, const char* map, robot_t robot, char* path, std::size_t size,
                                     std::int32_t* ticks ) {
            switch( static_cast< Client* >( context )->m_boards.partner_demo( map, timer::comparison_t::board_run,
			                                                                    robot, path, size, ticks ) ) {
            case boards::run_status_t::ready:
                return recorded_partner::demo_state_t::ready;
            case boards::run_status_t::downloading:
                return recorded_partner::demo_state_t::downloading;
            case boards::run_status_t::no_demo:
                return recorded_partner::demo_state_t::no_demo;
            case boards::run_status_t::unknown:
                return recorded_partner::demo_state_t::unknown;
            default:
                return recorded_partner::demo_state_t::failed;
            }
		};
		partner_sources.m_set_source = []( void* context, std::int32_t player, command_source_fn_t source,
		                                   void* source_context ) {
			return static_cast< Client* >( context )->m_engine.set_command_source( player, source, source_context );
		};
		partner_sources.m_teleport = []( void* context, std::int32_t player, const vector_t* position,
		                                 const vector_t* angles, const vector_t* velocity ) {
			return static_cast< Client* >( context )->m_engine.teleport( player, position, angles, velocity );
		};
		partner_sources.m_run   = member_callback< &Client::run_command >;
		partner_sources.m_toast = []( void* context, const char* text ) {
			static_cast< Client* >( context )->m_ui.toast( text, toast_t::info );
		};
		partner_sources.m_sync = []( void* context, const partner_sync::event_t& event ) {
			partner_sync::record( static_cast< Client* >( context )->m_partner_waits, event );
		};
		partner_sources.m_chat = []( void* context, std::int32_t player, const char* text ) {
			static_cast< Client* >( context )->m_chat.receive( player, 0, text, nullptr );
		};
		// an orange partner's runner on the coop scoreboard.
		// the chat keeps the name-change lines this causes out of its feed.
		partner_sources.m_name = []( void* context, const char* name ) {
			auto& client = *static_cast< Client* >( context );
			client.m_chat.client_renamed( name );
			return client.m_engine.name_second_player( name );
		};
		// what the partner drops goes where the run's went.
		partner_sources.m_entity = []( void* context, std::int32_t index, server_entity_t& entity ) {
			return static_cast< Client* >( context )->m_engine.server_entity( index, entity );
		};
		partner_sources.m_move = []( void* context, std::int32_t index, const vector_t* position,
		                             const vector_t* angles, const vector_t* velocity ) {
			return static_cast< Client* >( context )->m_engine.move_entity( index, position, angles, velocity );
		};
		partner_sources.m_problem = []( void* context, const char* why ) {
			static_cast< Client* >( context )->m_errors.emplace_back( why );
		};
		partner_sources.m_context         = this;
		partner_sources.m_timer_ticks     = member_callback< &Client::m_engine, &EngineBridge::cm_timer_ticks >;
		partner_sources.m_set_run_start   = member_callback< &Client::m_engine, &EngineBridge::set_run_start >;
		partner_sources.m_run_start_waits = member_callback< &Client::m_engine, &EngineBridge::run_start_waits >;
		partner_sources.m_set_view        = member_callback< &Client::m_engine, &EngineBridge::set_view_angles >;
		partner_sources.m_place           = member_callback< &Client::m_engine, &EngineBridge::place_player >;
		if( m_test_mode ) {
			partner_sources.m_client_view     = member_callback< &Client::m_engine, &EngineBridge::client_view >;
			partner_sources.m_sent_eye_angles = member_callback< &Client::m_engine, &EngineBridge::sent_eye_angles >;
		}
		partner_sources.m_game_root       = &Client::game_root;
		partner_sources.m_field           = member_callback< &Client::m_engine, &EngineBridge::server_entity_field >;
		partner_sources.m_paint           = member_callback< &Client::m_engine, &EngineBridge::paint_at >;
		partner_sources.m_sweep           = member_callback< &Client::m_engine, &EngineBridge::sweep >;
		partner_sources.m_players_collide = member_callback< &Client::m_engine, &EngineBridge::players_collide >;
		partner_sources.m_set_damage      = member_callback< &Client::m_engine, &EngineBridge::set_player_damage >;
		partner_sources.m_start           = member_callback< &Client::start_partner >;
		require( feature_t::recorded_partner, m_recorded_partner.install( partner_sources ),
		         "recorded_partner couldn't start: its settings or listeners couldn't be added" );

		// p2sr_test_drive: a player driven from a demo the way the
		// partner is, with the partner's engine side. test mode only.
		if( m_test_mode ) {
			recorded_partner::test_drive_sources_t drive_sources{ };
			drive_sources.m_events          = &m_events;
			drive_sources.m_replay          = recorded_partner::replay_sources( partner_sources );
			drive_sources.m_player          = member_callback< &Client::m_engine, &EngineBridge::server_player >;
			drive_sources.m_drawn           = member_callback< &Client::m_engine, &EngineBridge::drawn_view >;
			drive_sources.m_user_data       = m_user_data.c_str( );
			drive_sources.m_timer_ticks     = partner_sources.m_timer_ticks;
			drive_sources.m_run_start_waits = partner_sources.m_run_start_waits;
			drive_sources.m_partner_slot =
			    member_callback< &Client::m_recorded_partner, &recorded_partner::RecordedPartner::slot >;
			drive_sources.m_partner_clock =
			    member_callback< &Client::m_recorded_partner, &recorded_partner::RecordedPartner::run_clock >;
			drive_sources.m_game_root = &Client::game_root;

			// the player can die.
			drive_sources.m_replay.m_set_damage = nullptr;
			require( m_test_drive.install( drive_sources ),
			         "p2sr_test_drive couldn't start: no room for its event listeners" );
		}

		// the practice tools (3.6): each checks its row and run mode when used,
		// so nothing here depends on the mode at start.
		practice::practice_sources_t tool_sources{ };
		tool_sources.m_events    = &m_events;
		tool_sources.m_config    = &m_config;
		tool_sources.m_state     = &m_game_state;
		tool_sources.m_user_data = m_user_data.c_str( );
		tool_sources.m_context   = this;
		tool_sources.m_run       = member_callback< &Client::run_command >;
		tool_sources.m_teleport  = []( void* client, const vector_t* position, const vector_t* angles,
                                      const vector_t* velocity ) {
            return static_cast< Client* >( client )->m_engine.teleport( 0, position, angles, velocity );
		};
		tool_sources.m_cvar  = member_callback< &Client::variable_value >;
		tool_sources.m_toast = []( void* client, const char* text ) {
			static_cast< Client* >( client )->m_ui.toast( text, toast_t::success );
		};
		tool_sources.m_mode        = member_callback< &Client::mode >;
		tool_sources.m_keep_cheats = []( void* client ) {
			return static_cast< const Client* >( client )->solo_coop_run( );
		};
		// a P2SR guest follows the host's mode over the coop link.
		tool_sources.m_guest_follows = []( void* client ) {
			const Client& self = *static_cast< const Client* >( client );
			return self.m_coop_link.installed( ) && self.m_game_state.m_coop_role == coop_role_t::host &&
			       self.m_engine.coop_partner( ) == coop_partner_t::p2sr;
		};
		tool_sources.m_splitscreen = []( void* client ) {
			return static_cast< const Client* >( client )->m_engine.coop_partner( ) == coop_partner_t::splitscreen;
		};
		tool_sources.m_row = []( void* client, feature_t row ) {
			const auto&       self  = *static_cast< Client* >( client );
			const std::size_t index = static_cast< std::size_t >( row );
			return index < feature_count && self.m_features[ index ] != 0 && self.m_available[ index ];
		};
		// instant savestates: through the engine bridge, which runs
		// them at the start of a frame and tells the tools how it went.
		tool_sources.m_instant = []( void* client, bool load, std::size_t slot ) {
			auto& self = *static_cast< Client* >( client );
			// what the fixes keep of the frames before a load isn't the game's
			// any more.
			constexpr savestate_done_fn_t done = []( void* context, const savestate_done_t& result ) {
				auto&      owner  = *static_cast< Client* >( context );
				const bool loaded = result.m_op == savestate_op_t::load;
				owner.m_fixes.hold_render_threading( false );
				if( loaded && result.m_ok )
					owner.m_fixes.invalidate_render_caches( );
				// the load let go of every held button, the partner view's too.
				owner.m_remote_view.savestate_done( loaded, result.m_ok );
				owner.m_recorded_partner.savestate_done( loaded, result.m_slot + 1, result.m_ok );
				practice::Practice::instant_done(
				    &owner.m_practice_tools, practice::instant_done_t{ loaded, result.m_slot + 1, result.m_ok,
				                                                       result.m_ms, result.m_bytes, result.m_error } );
			};
			if( slot < 1 || !self.m_engine.request_savestate( load ? savestate_op_t::load : savestate_op_t::save,
			                                                  slot - 1, done, client ) )
				return false;
			self.m_fixes.hold_render_threading( true );
			return true;
		};
		tool_sources.m_instant_online_test = m_test_mode;
		tool_sources.m_instant_problem     = []( void* client ) -> const char* {
            const auto& self = *static_cast< const Client* >( client );
            if( const char* need = self.savestates_need( ) )
                return need;
            if( !self.m_instant_problem.empty( ) )
                return self.m_instant_problem.c_str( );
            return self.m_engine.instant_savestates( ) ? nullptr : self.m_engine.instant_savestates_problem( );
		};
		// a coop guest's bookmarks go through its P2SR host, whose server
		// moves the guest's player, the partner.
		tool_sources.m_host_problem = []( void* client ) -> const char* {
			const auto& self = *static_cast< const Client* >( client );
			return self.feature_available( feature_t::coop_link )
			           ? self.m_coop_link.teleport_problem( )
			           : "the coop link couldn't start, and only the host's game can move a player";
		};
		tool_sources.m_ask_host = []( void* client, const practice::bookmark_t& bookmark ) {
			return static_cast< Client* >( client )->m_coop_link.request_teleport(
			    { bookmark.m_position, bookmark.m_angles, bookmark.m_velocity } );
		};
		tool_sources.m_teleport_guest = []( void* client, const vector_t* position, const vector_t* angles,
		                                    const vector_t* velocity ) {
			return static_cast< Client* >( client )->m_engine.teleport( 1, position, angles, velocity );
		};
		tool_sources.m_timer      = &m_timer;
		tool_sources.m_triggers   = &m_triggers;
		const bool practice_ready = m_practice_tools.install( tool_sources );
		for( const feature_t row : { feature_t::teleports, feature_t::noclip, feature_t::timescale,
		                             feature_t::segment_loops, feature_t::savestates } )
			m_available[ static_cast< std::size_t >( row ) ] = practice_ready;
		require( practice_ready, "practice tools unavailable: their key settings or listeners couldn't be added" );
		// savestates are instant ones or none: a start that tried
		// them and failed takes their row away; a start without them keeps
		// it, saying what they need (savestates_need).
		install_instant_savestates( );

		// viewsnaps (docs/viewsnaps-plan.md): the count divider is the game's
		// mouse read's (platform/raw_mouse.h).
		viewsnaps::sources_t snap_sources{ };
		const std::string    user_routes = m_user_data + "/viewsnaps/user";
		snap_sources.m_events            = &m_events;
		snap_sources.m_config            = &m_config;
		snap_sources.m_context           = this;
		snap_sources.m_base_folder       = viewsnap_base( ).c_str( );
		snap_sources.m_user_folder       = user_routes.c_str( );
		snap_sources.m_run               = member_callback< &Client::run_command >;
		snap_sources.m_cvar              = member_callback< &Client::variable_value >;
		snap_sources.m_cvar_text         = member_callback< &Client::variable_text >;
		snap_sources.m_toast             = []( void* client, const char* text, bool warning ) {
            static_cast< Client* >( client )->m_ui.toast( text, warning ? toast_t::warning : toast_t::info );
		};
		snap_sources.m_where = []( void* client, settings::here_t& here, bool& challenge, std::string& category ) {
			const Client&       self  = *static_cast< const Client* >( client );
			const game_state_t& state = self.m_game_state;
			settings::play_t    play{ };
			play.m_in_level = state.m_map[ 0 ] != '\0';
			play.m_coop = play.m_in_level && ( cm::coop_map( state.m_map ) || state.m_coop_role != coop_role_t::none );
			play.m_blue = state.m_coop_role != coop_role_t::guest;
			play.m_orange         = state.m_coop_role == coop_role_t::guest || state.m_splitscreen;
			play.m_challenge_mode = state.m_challenge_mode;
			play.m_practice       = self.m_mode == run_mode_t::practice;
			here.m_possible       = settings::possible_conditions( play );
			here.m_map            = state.m_map;
			challenge             = state.m_challenge_mode;
			category = viewsnaps::srconfigs_category( state.m_challenge_mode, play.m_coop, self.solo_coop_run( ) );
		};
		// +zoom (IN_ZOOM, 1 << 19 in the public SDK's in_buttons.h).
		snap_sources.m_zoomed = []( void* client ) {
			return ( static_cast< const Client* >( client )->m_game_state.m_player.m_buttons & ( 1u << 19 ) ) != 0;
		};
		// the fixes install at the first frame (fixes_installed): until the
		// read is hooked the row is unavailable, so these aren't called.
		snap_sources.m_set_divider = []( void* client, std::uint32_t x, std::uint32_t y ) {
			static_cast< Client* >( client )->m_fixes.raw_mouse( ).set_count_divider( x, y );
		};
		snap_sources.m_divide = []( void* client, const std::int32_t* raw, std::size_t reads, std::int32_t* game ) {
			const RawMouse& mouse = static_cast< const Client* >( client )->m_fixes.raw_mouse( );
			CountDivider    probe = mouse.count_divider( );
			for( std::size_t read = 0; read < reads; ++read ) {
				int x = raw[ read * 2 ];
				int y = raw[ read * 2 + 1 ];
				probe.apply( x, y );
				game[ read * 2 ]     = x;
				game[ read * 2 + 1 ] = y;
			}
			return mouse.divider_installed( );
		};
		snap_sources.m_view = []( void* client, float& pitch, float& yaw ) {
			const game_state_t& state = static_cast< const Client* >( client )->m_game_state;
			pitch                     = state.m_player.m_angles.m_x;
			yaw                       = state.m_player.m_angles.m_y;
			return state.m_map[ 0 ] != '\0' && state.m_player.m_known;
		};
		snap_sources.m_hint = []( void* client, const viewsnaps::hint_view_t& view ) {
			static_cast< Client* >( client )->m_viewsnap_hud.show( view );
		};
		m_viewsnaps_ready = m_viewsnaps.install( snap_sources );
		require( m_viewsnaps_ready, "viewsnaps couldn't start: their settings or listeners couldn't be added" );

		// split triggers split that timer. a map's set is read when the map
		// loads: the user's file, else the base set (docs/triggers.md).
		const bool timer_ready = feature_available( feature_t::cm_timer );
		require( feature_t::triggers,
		         timer_ready && m_triggers.install( m_events, triggers::timer_listener( m_timer ) ),
		         timer_ready ? "triggers couldn't start: no room for their event listeners"
		                     : "triggers unavailable: they split the CM timer, which couldn't start" );
		// the ghost listens after the timer, so the timer has judged the
		// attempt when the ghost sees it end. it draws into the world while an
		// attempt races it: the run the splits compare against, from the
		// boards' demo of it unless it is the local PB (#360, #371; the boards
		// install later, before any frame).
		ghost::ghost_sources_t ghost_sources{ &m_events, &m_timer, m_user_data.c_str( ),
		                                      m_screen_lines ? &m_engine.world_draw( ) : nullptr };
		ghost_sources.m_run_demo = []( void* context, const char* map, timer::comparison_t comparison, robot_t robot,
		                               char* path, std::size_t size ) {
			switch( static_cast< Client* >( context )->m_boards.run_demo( map, comparison, robot, path, size ) ) {
			case boards::run_status_t::ready:
				return ghost::demo_state_t::ready;
			case boards::run_status_t::downloading:
				return ghost::demo_state_t::downloading;
			case boards::run_status_t::no_demo:
				return ghost::demo_state_t::no_demo;
			case boards::run_status_t::unknown:
				return ghost::demo_state_t::unknown;
			default:
				return ghost::demo_state_t::failed;
			}
		};
		ghost_sources.m_board_revision = member_callback< &Client::m_boards, &boards::Boards::runs_revision >;
		ghost_sources.m_robot          = member_callback< &Client::m_engine, &EngineBridge::robot >;
		ghost_sources.m_model          = member_callback< &Client::m_engine, &EngineBridge::show_ghost_model >;
		ghost_sources.m_context        = this;
		require( feature_t::pb_ghost, timer_ready && m_ghost.install( ghost_sources ),
		         timer_ready ? "pb_ghost couldn't start: no memory for its buffers or no room for its listeners"
		                     : "pb_ghost unavailable: it needs the CM timer, which couldn't start" );
		// the coop link: with a partner on the client too, both show
		// the host's timer. it follows the CM timer and talks through the
		// engine bridge's coop channel, whose lines it takes as a guest.
		coop::link_sources_t link_sources{ };
		link_sources.m_events  = &m_events;
		link_sources.m_timer   = &m_timer;
		link_sources.m_context = this;
		link_sources.m_role    = []( void* context ) {
            return static_cast< Client* >( context )->m_game_state.m_coop_role;
		};
		link_sources.m_partner         = member_callback< &Client::m_engine, &EngineBridge::coop_partner >;
		link_sources.m_send            = member_callback< &Client::m_engine, &EngineBridge::send_coop_sync >;
		link_sources.m_set_setting     = member_callback< &Client::m_engine, &EngineBridge::set_coop_setting >;
		link_sources.m_partner_setting = member_callback< &Client::m_engine, &EngineBridge::coop_partner_setting >;
		// coop fullgame runs too; the timer refuses to follow until it is installed below.
		link_sources.m_fullgame = &m_fullgame;
		// the host's Run / Practice mode is its guest's too.
		link_sources.m_mode = member_callback< &Client::mode >;
		// the guest's bookmarks need a host of their protocol.
		link_sources.m_protocol = member_callback< &Client::m_engine, &EngineBridge::coop_partner_protocol >;
		link_sources.m_ask      = member_callback< &Client::m_engine, &EngineBridge::send_coop_ask >;
		require( feature_t::coop_link, timer_ready && m_coop_link.install( link_sources ),
		         timer_ready ? "coop_link couldn't start: no room for its event listeners"
		                     : "coop_link unavailable: it shares the CM timer, which couldn't start" );
		if( feature_available( feature_t::coop_link ) ) {
			m_engine.set_coop_sync_listener( &coop::Link::sync_listener, &m_coop_link );
			m_engine.set_coop_ask_listener( &coop::Link::ask_listener, &m_coop_link );
			// the coop spawn fix talks to orange's client through the
			// link, whether or not the link's own row is on.
			coop_spawn_link_t spawn{ };
			spawn.m_send    = member_callback< &Client::m_coop_link, &coop::Link::send_spawn >;
			spawn.m_post    = member_callback< &Client::m_coop_link, &coop::Link::post_spawn >;
			spawn.m_partner = member_callback< &Client::m_coop_link, &coop::Link::partner_spawn >;
			spawn.m_context = this;
			m_fixes.coop_spawn( ).set_link( spawn );
			m_coop_link.set_spawn_listener( &CoopSpawn::line_listener, &m_fixes.coop_spawn( ) );
			m_coop_link.set_mode_listener( &Client::follow_host_mode, this );
			// either player restarts: the host runs its own Restart for
			// a guest's request, unless it is in a menu or loading; the guest
			// hears the answer.
			m_coop_link.set_restart_listener(
			    []( void* context ) {
				    auto&               client = *static_cast< Client* >( context );
				    const game_state_t& state  = client.m_game_state;
				    if( !state.m_map[ 0 ] || state.m_loading || state.m_paused || client.m_pause.showing( ) )
					    return coop::restart_answer_t::busy;
				    return client.m_restart.request( ) ? coop::restart_answer_t::done : coop::restart_answer_t::refused;
			    },
			    this );
			m_coop_link.set_restart_answer_listener(
			    member_callback< &Client::m_restart, &restart::Restart::host_answered >, this );
			// a guest's bookmark: the host's practice tools move the
			// guest's player, or say why not; the guest hears the answer.
			m_coop_link.set_teleport_listener(
			    []( void* context, const coop::teleport_request_t& request ) {
				    return static_cast< Client* >( context )->m_practice_tools.guest_load(
				        request.m_position, request.m_angles, request.m_velocity );
			    },
			    this );
			m_coop_link.set_teleport_answer_listener(
			    member_callback< &Client::m_practice_tools, &practice::Practice::host_answered >, this );
		}
		require( m_events.add_listener< map_loaded_event_t >(
		             []( void* client, const map_loaded_event_t& event ) {
			             static_cast< Client* >( client )->map_loaded( event.m_map );
		             },
		             this ),
		         "map loads go unheard: no trigger set loads" );
		// the shipped base sets are copied into user data on a worker; user/ is never touched.
		// then, unless the setting is off, newer upstream sets are fetched online once a day.
		const upstream::options_t update{ nullptr, nullptr, user_agent( ), unix_time( ), nullptr };
		m_base_triggers.start( ( core_folder( ) + "/triggers/base" ).c_str( ), m_user_data.c_str( ),
		                       triggers::base_updates_enabled( m_config ) ? &update : nullptr );
		// the viewsnap base routes the same way (srconfigs); a new set is read at the next start.
		m_base_viewsnaps.start( ( core_folder( ) + "/viewsnaps/base" ).c_str( ), m_user_data.c_str( ),
		                        viewsnaps::base_updates_enabled( m_config ) ? &update : nullptr );
		require( m_events.add_listener< level_start_event_t >(
		             []( void* client, const level_start_event_t& event ) {
			             static_cast< Client* >( client )->level_started( event.m_map );
		             },
		             this ),
		         "level starts go unheard: the main menu's Continue loads its chamber outside challenge mode" );

		// the fullgame timer is the autosplitter row: its category's rules
		// start and end a run across maps, and it splits on map changes.
		// load_removal is how it counts the time between maps.
		// a chapter run's setups go to the server's player through the bridge.
		fullgame::fullgame_sources_t fullgame_sources{ &m_events, &m_store, &m_config, nullptr };
		fullgame_sources.m_give_setup = []( void* context, const fullgame::chapter_setup_t& setup, const char*& why ) {
			return static_cast< Client* >( context )->m_engine.give_chapter_setup( setup.m_betsrighter, setup.m_fly,
			                                                                       why );
		};
		fullgame_sources.m_give_context = this;
		// a fullgame run counts the same way as a cm attempt.
		fullgame_sources.m_not_legal         = not_legal;
		fullgame_sources.m_not_legal_context = this;
		require( feature_t::autosplitter, m_fullgame.install( fullgame_sources ),
		         "autosplitter couldn't start: no room for its event listeners" );
		require( feature_t::load_removal, feature_available( feature_t::autosplitter ),
		         "load_removal unavailable: the fullgame timer couldn't start" );
	}

	// the boards: the leaderboard's worker starts here but asks nothing
	// until a screen wants a board (the CM browser, when it shows a
	// chamber; the menu only reads the cache). a board run's demo plays
	// through the CM browser's watch flow, a video opens in the browser.
	void Client::install_boards( ) {
		boards::boards_sources_t boards_sources{ };
		boards_sources.m_leaderboard = &m_leaderboard;
		boards_sources.m_events      = &m_events;
		boards_sources.m_config      = &m_config;
		boards_sources.m_actions     = { member_callback< &Client::m_cm_watch, &boards::DemoWatch::play >,
		                                 member_callback< &Client::switch_demo >,
		                                 []( void*, const char* url ) { return os::open_url( url ); },
		                                 member_callback< &Client::play_local_pb >, this };
		boards_sources.m_store       = &m_store;
		boards_sources.m_user_data   = m_user_data.c_str( );
		// the first start imports the player's data once the game told their
		// Steam ID, with a toast when it starts and ends.
		boards_sources.m_toast         = member_callback< &Client::m_ui, &Ui::toast >;
		boards_sources.m_toast_context = this;
		boards_sources.m_first_import  = true;
		require( feature_t::leaderboards,
		         m_leaderboard.install( m_config, m_store, m_user_data.c_str( ) ) && m_boards.install( boards_sources ),
		         "leaderboards unavailable: the board worker couldn't start or no room for its frame listener" );
		// "you" on the boards is the Steam ID the game runs as: the signed-in
		// account from the Steam API as soon as the game initialised Steam,
		// in the main menu. the frame listener asks only until it
		// knows, or until a map loads, where the level start's local player
		// takes over for a game without the Steam API's answer.
		struct steam_id_wait_t {
			static void frame( void* client, const frame_event_t& event ) {
				auto&               self     = *static_cast< Client* >( client );
				const std::uint64_t steam_id = self.m_engine.steam_account_id( );
				if( steam_id )
					self.m_boards.set_steam_id( steam_id );
				if( steam_id || event.m_state->m_map[ 0 ] )
					self.m_events.remove_listener< frame_event_t >( &frame, client );
			}
		};
		require( m_events.add_listener< frame_event_t >( &steam_id_wait_t::frame, this ),
		         "the boards learn your Steam ID only once a map loads: no room for their frame listener" );
		require( m_events.add_listener< level_start_event_t >(
		             []( void* client, const level_start_event_t& ) {
			             auto& self = *static_cast< Client* >( client );
			             self.m_boards.set_steam_id( self.m_engine.local_steam_id( ) );
		             },
		             this ),
		         "level starts go unheard: the boards don't know your Steam ID" );
	}

	// run mode: the badge goes to the HUD chip and the menu tag whenever
	// it changes (apply_enabled_state, or a game setting it reads), and
	// p2sr_mode switches through set_mode.
	void Client::install_run_mode( ) {
		run_mode::RunMode::sources_t run_sources{ };
		run_sources.m_events   = &m_events;
		run_sources.m_engine   = &m_engine;
		run_sources.m_context  = this;
		run_sources.m_set_mode = member_callback< &Client::set_mode >;
		run_sources.m_badge    = []( void* context, const run_mode::badge_t& badge ) {
            auto& client = *static_cast< Client* >( context );
            client.m_hud.set_badge( badge.m_text, badge.m_level );
            client.m_menu.set_badge( badge );
            client.m_cm.set_badge( badge );
            client.m_fullgame_menu.set_badge( badge );
            client.m_practice.set_badge( badge );
            client.m_demos_screen.set_badge( badge );
            client.m_pause.set_badge( badge );
            client.m_loading.set_badge( badge );
            client.m_preflight.refresh( );
		};
		require(
		    m_run_mode.install( run_sources ),
		    "run mode couldn't start: no room for its event listeners; the badge doesn't see the game's settings" );
		// a loaded native mod makes the badge "unverified mods" (plan section
		// 4). mods load and unload only at start, so it's read once here.
		m_run_mode.set_mods_source( member_callback< &mods::ModLoader::unverified_loaded >, &m_mods );
		// a Solo Co-op run keeps sv_cheats on for the robot switch, which
		// the rules allow for that category only: in a splitscreen
		// coop map, out of challenge mode, with a Solo Co-op category chosen.
		m_run_mode.set_cheats_source(
		    []( void* context ) {
			    const auto& client = *static_cast< const Client* >( context );
			    return client.solo_coop_run( );
		    },
		    this );
		// a game test run is never legal; its demos say so too.
		m_run_mode.set_test_mode( m_test_mode );
		// a development build is never legal either.
		m_run_mode.set_development_build( update_check::is_dev_build( version( ) ) );
		// nor a session with instant savestates' hooks; the badge
		// offers the restart that changes them.
		offer_restart( );
		require( !m_resumed || m_events.add_listener< frame_event_t >( &resume_frame, this ),
		         "the restart can't go back where you were: no room for its frame listener" );
		// development commands: refused in Run mode, and one left on
		// from practice marks the run.
		m_run_mode.set_development_source(
		    []( void* context ) {
			    auto& client = *static_cast< Client* >( context );
			    return client.m_engine.development_on( ) || client.m_fixes.coop_spawn( ).test( );
		    },
		    this );
		m_engine.set_development_gate(
		    []( void* context, const char* command ) {
			    return static_cast< Client* >( context )->m_run_mode.allow_development( command, &console_print_line,
			                                                                            nullptr );
		    },
		    this );
	}

	// the trigger editor and the trigger view: zones drawn in the world
	// through the bridge, p2sr_trigger from the game's binds, and a save that the
	// matcher reads at once (map_loaded again), so the next attempt uses
	// it. the Triggers page joins Settings and works in both modes.
	void Client::install_trigger_tools( ) {
		const auto reload_triggers = []( void* context ) {
			auto& client = *static_cast< Client* >( context );
			client.map_loaded( client.m_game_state.m_map );
			client.m_trigger_tools.refresh_view( );
		};
		triggers::tools_sources_t trigger_sources{ };
		trigger_sources.m_events    = &m_events;
		trigger_sources.m_binding   = member_callback< &Client::m_engine, &EngineBridge::key_binding >;
		trigger_sources.m_ui        = m_render.installed( ) ? &m_ui : nullptr;
		trigger_sources.m_state     = &m_game_state;
		trigger_sources.m_user_data = m_user_data.c_str( );
		trigger_sources.m_draw      = m_screen_lines ? &m_engine.world_draw( ) : nullptr;
		trigger_sources.m_config    = &m_config;
		trigger_sources.m_view      = member_callback< &Client::m_engine, &EngineBridge::view >;
		trigger_sources.m_mode      = member_callback< &Client::mode >;
		trigger_sources.m_set_view  = []( void* context, bool on ) {
            return static_cast< Client* >( context )->set_feature( feature_t::trigger_view, on ? 1 : 0 );
		};
		trigger_sources.m_reload       = reload_triggers;
		trigger_sources.m_map_entities = member_callback< &Client::m_engine, &EngineBridge::map_entities >;
		trigger_sources.m_context      = this;
		const bool tools_ready         = m_trigger_tools.install( trigger_sources );
		require( feature_t::trigger_editor, tools_ready,
		         "trigger_editor couldn't start: its keys, listener or panel were refused" );
		require( feature_t::trigger_view, tools_ready,
		         "trigger_view couldn't start: the trigger editor's tools were refused" );
		if( feature_available( feature_t::settings_screen ) ) {
			triggers::page_sources_t page_sources{ };
			page_sources.m_ui        = &m_ui;
			page_sources.m_events    = &m_events;
			page_sources.m_settings  = &m_settings;
			page_sources.m_user_data = m_user_data.c_str( );
			page_sources.m_state     = &m_game_state;
			page_sources.m_reload    = reload_triggers;
			page_sources.m_edit      = member_callback< &Client::open_trigger_editor >;
			page_sources.m_context   = this;
			require( m_triggers_page.install( page_sources ),
			         "the Triggers page couldn't start: the UI refused its document or data" );
		}
	}

	bool Client::open_trigger_editor( ) {
		if( !m_trigger_tools.edit( ) )
			return false;

		if( m_pause.showing( ) )
			m_pause.close( );
		if( m_ui.showing( settings::SettingsScreen::screen_id ) )
			m_settings.close( );
		m_triggers_page.close( );
		resume_game( );
		return true;
	}

	const std::string& Client::viewsnap_base( ) {
		if( m_viewsnap_base.empty( ) )
			m_viewsnap_base = viewsnaps::base_to_read( ( core_folder( ) + "/viewsnaps/base" ).c_str( ),
			                                           m_user_data.c_str( ) );
		return m_viewsnap_base;
	}

	bool Client::open_viewsnap_editor( ) {
		if( !m_viewsnaps_panel.open( ) )
			return false;

		m_session_panel.close( );
		if( m_pause.showing( ) )
			m_pause.close( );
		if( m_ui.showing( settings::SettingsScreen::screen_id ) )
			m_settings.close( );
		resume_game( );
		return true;
	}

	// the custom crosshair and portal indicator: screen rects in the
	// overlay, the held portal gun from the bridge (each split-screen
	// robot's, #1399, and each view's centre, #1412), the window's height, and a live preview
	// on the Crosshair section's heading.
	void Client::update_stock_crosshair( ) {
		m_fixes.stock_crosshair( m_crosshair.drawing_crosshair( ), m_crosshair.hiding_brackets( ),
		                         m_crosshair.resolution( ) ? static_cast< int >( crosshair::resolution_height ) : 0 );
	}

	void Client::install_crosshair( ) {
		crosshair::crosshair_sources_t sources{ };
		sources.m_events     = &m_events;
		sources.m_config     = &m_config;
		sources.m_draw       = m_screen_lines ? &m_engine.world_draw( ) : nullptr;
		sources.m_portal_gun = []( void* context, std::int32_t slot, crosshair::quickhud_state_t& out ) {
			EngineBridge::portal_gun_t gun{ };
			if( !static_cast< Client* >( context )->m_engine.portal_gun( slot, gun ) )
				return false;
			out.m_held          = gun.m_held;
			out.m_can_fire[ 0 ] = gun.m_can_fire[ 0 ];
			out.m_can_fire[ 1 ] = gun.m_can_fire[ 1 ];
			out.m_placed[ 0 ]   = gun.m_placed[ 0 ];
			out.m_placed[ 1 ]   = gun.m_placed[ 1 ];
			return true;
		};
		// Scale with resolution scales with the window's height.
		sources.m_window_height = []( void* context ) {
			view_matrix_t matrix{ };
			float         width{ }, height{ };
			return static_cast< Client* >( context )->m_engine.view( matrix, width, height ) ? height : 0.0f;
		};
		sources.m_game_draws = []( void* context, std::int32_t slot ) {
			bool shown = true;
			static_cast< Client* >( context )->m_engine.crosshair_drawn( slot, shown );
			return shown;
		};
		// the player's hud_quickinfo, only read; found once.
		sources.m_quickinfo = []( void* context ) {
			static const con_var_t* quickinfo{ };
			if( !quickinfo )
				quickinfo = static_cast< const Client* >( context )->m_engine.find_variable( "hud_quickinfo" );
			return !quickinfo || quickinfo->value_integer( ) != 0;
		};
		sources.m_set_preview = []( void* context, const char* source ) {
			static_cast< Client* >( context )->m_settings.set_heading_image( crosshair::section, source );
		};
		// the pictures: PNGs from <user data>/crosshairs, drawn by a
		// HUD document; the folder is listed again while Settings is open.
		sources.m_settings_open = []( void* context ) {
			return static_cast< Client* >( context )->m_ui.showing( settings::SettingsScreen::screen_id );
		};
		// hiding the portal indicator hides the stock brackets too, and
		// Scale with resolution sizes the stock crosshair too.
		sources.m_stock_changed = []( void* context ) { static_cast< Client* >( context )->update_stock_crosshair( ); };
		sources.m_controlled_slot = member_callback< &Client::m_engine, &EngineBridge::controlled_slot >;
		sources.m_view_centre     = member_callback< &Client::m_engine, &EngineBridge::split_view_centre >;
		sources.m_ui              = m_render.installed( ) ? &m_ui : nullptr;
		sources.m_user_data       = m_user_data.c_str( );
		sources.m_context         = this;
		const bool  ready         = m_crosshair.install( sources );
		const char* why = m_screen_lines ? "the custom crosshair couldn't start: its settings or listeners were refused"
		                                 : "the custom crosshair is unavailable: world drawing is";
		require( feature_t::custom_crosshair, ready, why );
		require( feature_t::custom_quickhud, ready, why );
		if( ready && sources.m_ui && !m_crosshair.folder( ).empty( ) )
			m_settings.set_heading_button( crosshair::section, "Open folder",
			                               member_callback< &Client::m_crosshair, &crosshair::Crosshair::open_folder >,
			                               this );
		// the colours take two more digits for their opacity: the
		// picker's alpha strip edits them.
		for( const char* colour : { crosshair::colour_setting, crosshair::blue_setting, crosshair::orange_setting } )
			m_settings.set_colour_alpha( colour, nullptr );
	}

	cm::upload_check_t Client::upload_check( ) const noexcept {
		return { m_test_mode, m_timer.state( ) != timer::timer_state_t::idle, m_timer.practice( ),
		         m_timer.not_legal( ) };
	}

	void Client::finish_opened( ) {
		// the stock scoreboard shows when hide_cm_popup is off; a demo's
		// finish isn't the player's.
		if( !feature_active( feature_t::hide_cm_popup ) || m_game_state.m_demo_playback ||
		    m_timer.state( ) != timer::timer_state_t::finished )
			return;

		cm::finish_input_t input{ };
		input.m_map         = m_timer.map( );
		input.m_ticks       = m_timer.ticks( );
		input.m_previous_pb = m_timer.pb_ticks( );
		input.m_splits      = m_timer.checkpoints( );
		input.m_split_count = m_timer.checkpoint_count( );
		// each split's coop players against the same players compared.
		std::array< timer::row_players_t, cm::max_finish_splits > players{ };
		for( std::size_t index = 0; index < players.size( ) && index < input.m_split_count; ++index )
			m_timer.players( input.m_splits[ index ].m_split.m_name, players[ index ] );
		input.m_players     = players.data( );
		input.m_sum_of_best = m_timer.chamber_sum_of_best( );
		input.m_check       = upload_check( );
		// only this game's server reads its session's mark; a guest's copy decides nothing.
		input.m_cheat_session = m_game_state.m_server_visible && m_match_lobby.cheat_marked( );
		input.m_saved         = m_timer.saved( );
		input.m_guarded       = m_leaderboard_guard.hooked( );
		input.m_board_known   = feature_available( feature_t::leaderboards ) &&
		                      m_boards.lookup( input.m_map, input.m_board );
		input.m_coop       = m_game_state.m_coop_role != coop_role_t::none;
		input.m_coop_guest = m_timer.following( );
		// the recorded partner's wait for the player.
		input.m_partner_waited = m_recorded_partner.waited( );
		// and each of its waits.
		if( m_recorded_partner.armed( ) )
			input.m_partner_sync = &m_partner_waits;

		cm::finish_view_t view{ };
		cm::build_finish( input, view );
		// the attempt's demo was filed at the game's finish, just before this.
		const bool can_watch = !m_demos.finished_demo( ).empty( );
		console_detail( "[p2sr] run finished: %s %s, %s; %s%s%s\n", view.m_name, view.m_time, view.m_status,
		                view.m_boards, view.m_partner_waited ? "; recorded partner waited " : "", view.m_partner_wait );
		m_cm_finish.open( view, can_watch );
	}

	// challenge mode starts the way the game's challenge mode menu does.
	// without that path (p2sr_status says why), and for every other start,
	// the map loads and sv_bonus_challenge is set once it started
	// (level_started): a level load recomputes it from the match session,
	// and one left from a challenge mode run could otherwise keep it on.
	bool Client::start_map( const char* map, bool challenge ) {
		if( !map || ( challenge ? !find_cm_map( map ) : !find_cm_map( map ) && !find_transition_map( map ) ) )
			return false;

		// a coop map never starts in single player: only the host of
		// a coop session with its partner there starts one, and changelevel
		// keeps the partner where disconnect and the challenge mode menu's
		// path would drop them.
		const bool coop = cm::coop_map( map );
		if( coop && !cm::coop_partner_ready( m_game_state.m_coop_role, m_engine.coop_partner( ) ) )
			return false;

		// the game's own challenge mode session keeps it on by itself.
		if( !coop && challenge && m_engine.start_challenge_mode( map ) ) {
			m_start_map[ 0 ] = '\0';
			m_engine.challenge_at_level_init( nullptr, false );
			return true;
		}

		// a map command straight from a challenge mode session ends in a
		// fatal error in client.dll (seen in game); leaving the map
		// first doesn't. at the menu it does nothing.
		char command[ 96 ];
		std::snprintf( command, sizeof( command ), "%s %s", coop ? "changelevel" : "disconnect; map", map );
		if( !m_engine.run_command( command ) )
			return false;

		copy_text( m_start_map, map );
		m_start_challenge = challenge;
		// a coop map's end flags need it before the level spawns.
		m_engine.challenge_at_level_init( coop ? map : nullptr, challenge );
		return true;
	}

	bool Client::play_chamber( const char* map ) {
		return m_preflight.start( { []( void* context, const char* target, const char* ) {
			                           return static_cast< Client* >( context )->start_map( target, true );
		                           },
		                            this, map, nullptr } );
	}

	bool Client::request_restart( bool resume ) {
		static constexpr auto restart = []( void* context, const char*, const char* ) {
			return static_cast< Client* >( context )->m_restart.request( );
		};
		static constexpr auto resume_restart = []( void* context, const char*, const char* ) {
			auto& client = *static_cast< Client* >( context );
			return client.resume_game( ) && client.m_restart.request( );
		};
		// nothing to restart: the restart says why, and nothing waits.
		if( m_restart.plan( ).m_kind == restart::reset_kind_t::unavailable )
			return m_restart.request( );

		return m_preflight.start( { resume ? +resume_restart : +restart, this, nullptr, nullptr } );
	}

	bool Client::start_solo_coop( const char* map, bool challenge ) {
		if( !map || !cm::coop_map( map ) )
			return false;

		// a Solo Co-op session changes its level, as Select chamber does: seen
		// in game, leaving one first loads the map and never joins it.
		if( m_game_state.m_map[ 0 ] && m_game_state.m_splitscreen )
			return resume_game( ) && start_map( map, challenge );

		// a map command from a challenge mode session ends in a fatal error
		// (see start_map); leaving the map first doesn't.
		char command[ 96 ];
		std::snprintf( command, sizeof( command ), "disconnect; ss_map %s", map );
		if( !run_command( command ) )
			return false;

		// challenge mode is set once its level starts, as for
		// start_map, and before it spawns, for the end flags.
		copy_text( m_start_map, map );
		m_start_challenge = challenge;
		m_engine.challenge_at_level_init( map, challenge );
		return true;
	}

	// once sv_cheats was on in a match session, the game marks the session
	// for good, and every later level end sends ChallengeModeCheatSession
	// instead of the result (docs/re/coop.md, "The session's cheat mark").
	// a level that starts in run mode with the server's sv_cheats off is a
	// clean run, so the mark goes; sv_cheats going on again marks it again.
	// which levels: cm::clears_cheat_mark.
	void Client::clear_session_cheats( const char* map ) {
		const con_var_t* cheats = m_engine.find_variable( "sv_cheats" );
		if( !cheats || !cm::clears_cheat_mark( m_mode, m_game_state, map, cheats->value_integer( ) ) ||
		    !m_match_lobby.cheat_marked( ) )
			return;

		if( m_engine.clear_cheats_flagged( ) && m_match_lobby.clear_cheat_mark( ) )
			console_detail( "[p2sr] sv_cheats is off at the level's start, so the session's cheat mark is cleared\n" );
		else
			console_print( "[p2sr] the session's cheat mark couldn't be cleared; this level's end sends no result\n" );
	}

	coop_lobby::coop_progress_t Client::coop_progress( void* context ) {
		const std::int32_t complete = static_cast< const Client* >( context )->m_match_lobby.maps_complete( );
		if( complete < 0 )
			return coop_lobby::coop_progress_t::unknown;
		return complete ? coop_lobby::coop_progress_t::kept : coop_lobby::coop_progress_t::cleared;
	}

	void Client::level_started( const char* map ) {
		clear_session_cheats( map );
		remember_options( );
		restore_options( true );
		m_cvar_rows.level_started( );
		// the client's old key settings become game binds
		// once. not on the first frame: the game runs its config,
		// which starts with unbindall, a little later (a game run saw a
		// bind made then wiped), and by a level start it surely has.
		if( !m_old_keys_moved ) {
			m_old_keys_moved = true;
			game_options::sources_t binds{ };
			binds.m_binding = member_callback< &Client::m_engine, &EngineBridge::key_binding >;
			binds.m_command = member_callback< &Client::run_command >;
			binds.m_context = this;
			game_options::move_old_commands( binds );
			const std::size_t moved = game_options::move_old_keys( m_config, binds );
			if( moved > 0 )
				console_detail( "[p2sr] binds: %u keys of the client's old key settings are game binds now (the "
				                "Controls page lists them)\n",
				                static_cast< unsigned >( moved ) );
		}
		// Practice's Edit triggers started this map: that editor opens now.
		if( m_edit_triggers_map[ 0 ] ) {
			const bool edit          = map && std::strcmp( map, m_edit_triggers_map ) == 0;
			m_edit_triggers_map[ 0 ] = '\0';
			if( edit )
				open_trigger_editor( );
		}
		if( !m_start_map[ 0 ] )
			return;

		// every start of that level, a restart too, since a level load
		// resets it; another map ends it.
		if( map && std::strcmp( map, m_start_map ) == 0 )
			m_engine.run_command( m_start_challenge ? "sv_bonus_challenge 1" : "sv_bonus_challenge 0" );
		else {
			m_start_map[ 0 ] = '\0';
			m_engine.challenge_at_level_init( nullptr, false );
		}
	}

	void Client::held_keys_frame( void* context, const frame_event_t& event ) {
		auto&                        client = *static_cast< Client* >( context );
		game_options::held_sources_t sources{ };
		sources.m_binding = member_callback< &Client::m_engine, &EngineBridge::key_binding >;
		sources.m_command = member_callback< &Client::run_command >;
		sources.m_context = &client;
		// keys run their binds only while the game, not a menu or the
		// console, takes them: it isn't paused then.
		const game_state_t& state  = *event.m_state;
		const bool          stamps = client.m_mode == run_mode_t::run && client.m_demo_stamps.stamping( ) &&
		                    state.m_map[ 0 ] != '\0' && !state.m_loading && !state.m_paused && !state.m_demo_playback;
		client.m_engine.key_releases( ).take( [ &client, &sources, stamps ]( std::int32_t code, bool pressed ) {
			if( stamps )
				client.stamp_key( code, pressed );
			if( !pressed )
				game_options::release_key( sources, code );
		} );
	}

	// the Action commands a key's press or release ran through its bind, the
	// client's releases of a bind's other '+' commands among them, and a
	// custom action's one game action for its bind, through the
	// aliases they run: with any, the demo records the key and them.
	void Client::stamp_key( std::int32_t code, bool pressed ) {
		const char* key = settings::engine_key_name( code );
		if( !key )
			return;

		struct actions_t {
			Client*     m_client;
			char        m_text[ 256 ];
			std::size_t m_length;
		};
		actions_t              actions{ this, { }, 0 };
		const alias_visit_fn_t record = []( void* context, std::string_view command ) {
			auto&       actions = *static_cast< actions_t* >( context );
			std::string game_action;
			// "+p2sr_action <id>", or the game's "-p2sr_action <id>" for it.
			char part[ 64 ]{ };
			std::snprintf( part, sizeof( part ), "+%.*s",
			               static_cast< int >( command.size( ) > 0 ? command.size( ) - 1 : 0 ),
			               command.data( ) + ( command.empty( ) ? 0 : 1 ) );
			std::uint32_t id{ };
			if( !command.empty( ) && custom_actions::parse_action_bind( part, id ) ) {
				// a toggle's release does nothing.
				const custom_actions::action_t* action = actions.m_client->m_custom_actions.find( id );
				if( action && ( command.front( ) == '+' || action->m_mode != custom_actions::mode_t::toggle ) ) {
					for( const custom_actions::step_t& step : action->m_steps ) {
						if( step.m_kind == custom_actions::step_kind_t::game_action && !step.m_row.empty( ) )
							game_action = command.front( ) == '+' ? step.m_row : "-" + step.m_row.substr( 1 );
					}
				}
				command = game_action;
			}
			if( command.empty( ) || !run_mode::action_command( command ) )
				return;
			const std::string_view name = command.substr( 0, command.find( ' ' ) );
			const int              written =
			    std::snprintf( actions.m_text + actions.m_length, sizeof( actions.m_text ) - actions.m_length, "%s%.*s",
			                   actions.m_length ? "; " : "", static_cast< int >( name.size( ) ), name.data( ) );
			if( written > 0 && static_cast< std::size_t >( written ) < sizeof( actions.m_text ) - actions.m_length )
				actions.m_length += static_cast< std::size_t >( written );
		};

		// a command that runs an alias counts as the commands the alias runs.
		struct bound_t {
			EngineBridge*    m_engine;
			alias_visit_fn_t m_record;
			actions_t*       m_actions;
		};
		bound_t bound{ &m_engine, record, &actions };
		game_options::key_commands(
		    m_engine.key_binding( code ), pressed,
		    []( void* context, std::string_view command ) {
			    const auto& bound = *static_cast< const bound_t* >( context );
			    expand_aliases(
			        command,
			        []( void* engine, std::string_view name ) {
				        return static_cast< const EngineBridge* >( engine )->alias_value( name );
			        },
			        bound.m_engine, bound.m_record, bound.m_actions );
		    },
		    &bound );
		if( actions.m_length > 0 )
			m_demo_stamps.input( pressed, key, actions.m_text );
	}

	// an option held through loads (hold_fov, hold_viewmodel_fov) is kept
	// only while its hold is active: without it, the next load resets the
	// cvar anyway.
	bool Client::keeps( const game_options::kept_option_t& option ) const {
		return option.m_hold == feature_t::count || feature_active( option.m_hold );
	}

	// the client keeps the options the game doesn't archive through restarts:
	// the live values go into its own config. a value out of
	// the option's range (fps_max 0 while load_uncap lifts it) isn't kept.
	void Client::remember_options( ) {
		for( std::size_t index = 0; index < game_options::kept_option_count; ++index ) {
			game_options::RememberedCvar& option = m_remembered[ index ];
			float                         value{ };
			if( !option.owned( ) && keeps( game_options::kept_options[ index ] ) && option.cvar( ) &&
			    variable_value( option.cvar( ), value ) )
				option.remember( value );
		}
	}

	void Client::option_changed( const char* variable, float value ) {
		for( std::size_t index = 0; index < game_options::kept_option_count; ++index ) {
			game_options::RememberedCvar& option = m_remembered[ index ];
			if( keeps( game_options::kept_options[ index ] ) && option.cvar( ) && variable &&
			    std::strcmp( option.cvar( ), variable ) == 0 )
				option.remember( value );
		}
	}

	// the game started at its defaults (90, 50, 300): the last session's
	// values come back. owned_only: a level start, which sets again only the
	// options the client owns, so a load or a config can't change them.
	void Client::restore_options( bool owned_only ) {
		for( std::size_t index = 0; index < game_options::kept_option_count; ++index ) {
			char line[ 48 ]{ };
			if( ( !owned_only || m_remembered[ index ].owned( ) ) && keeps( game_options::kept_options[ index ] ) &&
			    m_remembered[ index ].restore_command( line, sizeof( line ) ) )
				m_engine.run_command( line );
		}
	}

	// once per map load, never during the level: the set is read from disk here.
	void Client::map_loaded( const char* map ) {
		// a recorded partner's session doesn't go on out of challenge mode. a
		// map started here gets it for sure only at its level start (level_started).
		const bool started = map && std::strcmp( map, m_start_map ) == 0;
		if( m_recorded_partner.session( ) && !( started ? m_start_challenge : m_game_state.m_challenge_mode ) )
			m_recorded_partner.stop( );
		// a cfg the player ran by hand bound imported keys again.
		keep_imported_binds( );
		const bool coop = m_game_state.m_coop_role != coop_role_t::none;
		if( m_triggers.load_map( m_user_data.c_str( ), feature_active( feature_t::triggers ) ? map : nullptr, coop,
		                         timer::cm_category ) )
			return;

		// a broken file is the player's to fix, so they hear about it.
		console_print( "[p2sr] triggers: %s\n", m_triggers.status( ) );
		char toast[ 192 ];
		std::snprintf( toast, sizeof( toast ), "This map's split triggers couldn't be read: %s", m_triggers.status( ) );
		m_ui.toast( toast, toast_t::warning );
	}
}

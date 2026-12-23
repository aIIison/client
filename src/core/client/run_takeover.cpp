#include "run_part.h"

#include "console.h"
#include "challenge_mode/cm_model.h"
#include "coop_part.h"
#include "demos_part.h"
#include "feature_table.h"
#include "game_part.h"
#include "hud_part.h"
#include "menus_part.h"
#include "part_callbacks.h"
#include "practice/practice.h"
#include "savestates/savestates.h"
#include "settings/session_rows.h"
#include "settings_part.h"
#include "text.h"
#include "tools_part.h"
#include "ui.h"

#include <array>
#include <cstdint>
#include <cstring>
#include <string>
#include <utility>

// the takeover: the run it plays, the player it plays it with, and its section on Session settings.
namespace p2sr {

	void RunPart::install_takeover( ) {
		const bool installed = m_takeover.install( takeover_sources( ) );

		m_client->require(
		    feature_t::takeover, installed,
		    "takeover couldn't start: its settings, its listeners or the player's controls were refused" );
	}

	takeover::takeover_sources_t RunPart::takeover_sources( ) {
		takeover::takeover_sources_t sources{ };

		// the player it plays, as the recorded partner is played.
		sources.m_replay          = recorded_partner::replay_sources( m_client->coop( ).partner_sources( ) );
		sources.m_player          = engine_callback< &EngineBridge::server_player >;
		sources.m_timer_ticks     = engine_callback< &EngineBridge::cm_timer_ticks >;
		sources.m_run_start_waits = engine_callback< &EngineBridge::run_start_waits >;
		sources.m_set_run_start   = run_callback< &RunPart::start_run_at >;
		sources.m_cvar            = member_callback< &Client::game, &GamePart::variable_value >;

		// what lets it hurry.
		sources.m_cheats_on = run_callback< &RunPart::cheats_for_takeover >;
		sources.m_can_cover = run_callback< &RunPart::can_cover_takeover >;

		// its lead-in, kept for the retries.
		sources.m_can_keep = run_callback< &RunPart::can_keep_lead_in >;

		sources.m_keep = []( void* client ) {
			return static_cast< Client* >( client )->run( ).request_lead_in( false );
		};
		sources.m_load = []( void* client ) {
			return static_cast< Client* >( client )->run( ).request_lead_in( true );
		};
		sources.m_drop = []( void* ) { savestates::drop( savestates::lead_in_slot ); };

		// what it follows, and the run.
		sources.m_events       = &m_client->events( );
		sources.m_config       = &m_client->config( );
		sources.m_state        = &m_client->game_state( );
		sources.m_robots       = run_callback< &RunPart::takeover_robots >;
		sources.m_run_demo     = run_callback< &RunPart::takeover_demo >;
		sources.m_run_revision = run_callback< &RunPart::takeover_revision >;
		sources.m_user_data    = m_client->user_data( ).c_str( );
		sources.m_game_root    = &Client::game_root;

		// what it asks of the client.
		sources.m_restart = run_callback< &RunPart::restart_for_takeover >;
		sources.m_fade_in = member_callback< &Client::ui, &Ui::fade_in_picture >;
		sources.m_show    = hud_callback< &HudPart::m_takeover_hud, &takeover::TakeoverHud::show >;
		sources.m_changed = run_callback< &RunPart::show_takeover_state >;
		sources.m_toast   = &show_toast< toast_t::info >;

		return sources;
	}

	// -- the run --

	// in Solo Co-op a recorded partner plays the other robot; without one the takeover plays both, and the player's own
	// is the one they control.
	takeover::robots_t RunPart::takeover_robots( ) const {
		takeover::robots_t robots{ };

		if( !cm::coop_map( m_client->game_state( ).m_map ) )
			return robots;

		const std::int32_t partner = m_client->coop( ).m_recorded_partner.slot( );
		robots.m_both              = partner < 0;
		robots.m_slot              = robots.m_both ? m_client->game( ).m_engine.controlled_slot( ) : 1 - partner;

		return robots;
	}

	ghost::demo_state_t RunPart::takeover_demo( const char* map, const takeover::robots_t& robots,
	                                            recorded_partner::run_files_t& files ) {
		if( !cm::coop_map( map ) )
			return compared_demo( map, files );

		// a partner that is still to come plays the same run.
		if( robots.m_both || m_client->coop( ).m_recorded_partner.slot( ) < 0 )
			return both_demos( map, robots.m_slot, files );

		return partner_run( files );
	}

	// as the ghost picks it, but a coop run needs both robots' demos: without them the PB leaves the WR.
	ghost::race_t RunPart::run_to_play( const char* map ) {
		boards::Boards&           boards     = m_client->menus( ).m_boards;
		const timer::comparison_t comparison = m_timer.comparison( );

		if( comparison == timer::comparison_t::world_record )
			return ghost::race_t::world_record;

		if( comparison == timer::comparison_t::board_run )
			return boards.run_picked( map ) ? ghost::race_t::board_run : ghost::race_t::world_record;

		if( cm::coop_map( map ) )
			return boards.own_pair_has_demos( map ) ? ghost::race_t::board_pb : ghost::race_t::world_record;

		return pb_from_board( map ) ? ghost::race_t::board_pb : ghost::race_t::local_pb;
	}

	// whether the PB on a map is the boards'. the timer knows it for the map it is on.
	bool RunPart::pb_from_board( const char* map ) {
		if( std::strcmp( m_client->game_state( ).m_map, map ) == 0 )
			return m_timer.pb_from_board( );

		recorded_partner::run_files_t local{ };
		timer::board_run_t            board{ };

		m_client->menus( ).m_boards.board_run( map, timer::comparison_t::personal_best, board );
		const bool recorded = local_pb_demo( map, local ) == ghost::demo_state_t::ready;

		return timer::board_pb_wins( recorded ? local.m_ticks : no_time, board.m_ticks );
	}

	void RunPart::describe_run( const char* map, timer::board_run_t& run ) {
		const ghost::race_t race = run_to_play( map );
		run.m_ticks              = no_time;

		if( race != ghost::race_t::local_pb ) {
			m_client->menus( ).m_boards.board_run( map, ghost::race_comparison( race ), run );
			return;
		}

		recorded_partner::run_files_t local{ };

		if( local_pb_demo( map, local ) == ghost::demo_state_t::ready ) {
			run.m_ticks = local.m_ticks;
			copy_text( run.m_label, "You (PB)" );
		}
	}

	// while the board's PB has no demo here, the local one.
	ghost::demo_state_t RunPart::compared_demo( const char* map, recorded_partner::run_files_t& files ) {
		const ghost::race_t race = run_to_play( map );

		if( race == ghost::race_t::local_pb )
			return local_pb_demo( map, files );

		// a board run's. the ghost has a download of its own, which a map that isn't loaded leaves alone.
		boards::Boards&           boards = m_client->menus( ).m_boards;
		char                      file[ max_store_path ]{ };
		const ghost::demo_state_t state = demo_state( boards.partner_demo(
		    map, ghost::race_comparison( race ), robot_t::none, file, sizeof( file ), &files.m_ticks ) );

		files.m_path = file;

		if( race != ghost::race_t::board_pb || state == ghost::demo_state_t::ready )
			return state;

		const ghost::demo_state_t local = local_pb_demo( map, files );

		return local == ghost::demo_state_t::ready ? local : state;
	}

	// the run the partner plays, as it read it: the two only fit together in one run.
	ghost::demo_state_t RunPart::partner_run( recorded_partner::run_files_t& files ) const {
		const recorded_partner::run_files_t* partner = m_client->coop( ).m_recorded_partner.run_files( );

		if( !partner )
			return ghost::demo_state_t::downloading;

		if( partner->m_other.empty( ) )
			return ghost::demo_state_t::no_demo;

		files = *partner;
		std::swap( files.m_path, files.m_other );

		return ghost::demo_state_t::ready;
	}

	// both robots' demos of the run, the player's own first.
	ghost::demo_state_t RunPart::both_demos( const char* map, std::int32_t slot,
	                                         recorded_partner::run_files_t& files ) {
		// both are asked for at once, so they download side by side.
		boards::Boards&           boards     = m_client->menus( ).m_boards;
		const timer::comparison_t comparison = ghost::race_comparison( run_to_play( map ) );
		char                      paths[ 2 ][ max_store_path ]{ };

		const ghost::demo_state_t blue = demo_state(
		    boards.partner_demo( map, comparison, robot_t::blue, paths[ 0 ], sizeof( paths[ 0 ] ), &files.m_ticks ) );
		const ghost::demo_state_t orange = demo_state(
		    boards.partner_demo( map, comparison, robot_t::orange, paths[ 1 ], sizeof( paths[ 1 ] ), nullptr ) );

		files.m_path  = paths[ slot ];
		files.m_other = paths[ 1 - slot ];

		return blue == ghost::demo_state_t::ready ? orange : blue;
	}

	// the newest demo of a PB the client recorded on the map.
	ghost::demo_state_t RunPart::local_pb_demo( const char* map, recorded_partner::run_files_t& files ) const {
		std::array< demo_t, 64 > demos{ };
		const std::size_t        count = m_client->store( ).demos( map, demos.data( ), demos.size( ) );

		for( std::size_t index = 0; index < count; ++index ) {
			if( !demos[ index ].m_pb )
				continue;

			files.m_path  = m_client->user_data( ) + "/demos/" + demos[ index ].m_file;
			files.m_ticks = demos[ index ].m_ticks;

			return ghost::demo_state_t::ready;
		}

		// the timer knows of a PB without one, on the map it is on.
		const bool loaded = std::strcmp( m_client->game_state( ).m_map, map ) == 0;
		const bool beaten = loaded && m_timer.local_pb_ticks( ) != no_time;

		return beaten ? ghost::demo_state_t::no_demo : ghost::demo_state_t::unknown;
	}

	std::uint32_t RunPart::takeover_revision( ) const {
		const boards::Boards& boards = m_client->menus( ).m_boards;

		return m_timer.revision( ) + boards.revision( ) + boards.runs_revision( ) +
		       m_client->coop( ).m_recorded_partner.runs_read( );
	}

	// with a recorded partner that is the partner's to say.
	void RunPart::start_run_at( std::int32_t tick ) {
		if( m_client->coop( ).m_recorded_partner.slot( ) < 0 )
			m_client->game( ).m_engine.set_run_start( tick );
	}

	// -- what it asks of the client --

	// the level loads: the run plays from its very start, not from a kept one. started from the pause menu, the game
	// has to run first.
	bool RunPart::restart_for_takeover( ) {
		return !m_instant_restart.busy( ) && request_restart( restart_t::resume_and_reload );
	}

	bool RunPart::cheats_for_takeover( ) {
		return m_client->tools( ).m_practice_tools.cheats_on( nullptr, nullptr );
	}

	// the cover is part of the HUD, which the player may have switched off.
	bool RunPart::can_cover_takeover( ) const {
		return m_client->hud( ).m_takeover_hud.installed( ) && m_client->feature_active( feature_t::hud );
	}

	bool RunPart::can_keep_lead_in( ) const {
		// a demo that isn't ours goes on: every retry would cut its file.
		const bool other_demo = m_client->game_state( ).m_demo_recording && !m_client->demos( ).m_demos.recording( );

		return !other_demo && !m_client->tools( ).instant_problem( );
	}

	// at the start of a later frame, as the player's own savestates.
	bool RunPart::request_lead_in( bool load ) {
		GamePart&            game      = m_client->game( );
		const savestate_op_t operation = load ? savestate_op_t::load : savestate_op_t::save;

		if( !game.m_engine.request_savestate( operation, savestates::lead_in_slot,
		                                      run_callback< &RunPart::lead_in_done >, m_client ) )
			return false;

		// a demo still being written would come back with every retry, over the file of its finish: a taken over
		// attempt has none.
		if( !load )
			m_client->demos( ).m_demos.stop_recording( );

		// the other robot lets go of what it holds: the player is back on their own.
		if( load )
			m_client->coop( ).m_robot_switch.level_restarts( );

		// the multicore fix leaves the render mode alone until it is done.
		game.m_fixes.hold_render_threading( true );
		return true;
	}

	void RunPart::lead_in_done( const savestate_done_t& result ) {
		const bool load = result.m_op == savestate_op_t::load;

		m_client->tools( ).savestate_ran( load && result.m_ok );

		if( result.m_ok )
			console_detail( "[p2sr] takeover: the lead-in %s in %.0f ms (%u MB)\n", load ? "loaded" : "was kept",
			                result.m_ms, static_cast< unsigned >( result.m_bytes >> 20 ) );

		// the takeover hears of the level's end itself.
		if( result.m_level_gone )
			return;

		// the load let go of every held button, the partner view's too, and took the partner back.
		CoopPart& coop = m_client->coop( );
		coop.m_remote_view.savestate_done( load, result.m_ok );
		coop.m_recorded_partner.savestate_done( load, recorded_partner::lead_in_slot, result.m_ok );

		// the timer, the split triggers and the place on the route line go with it.
		practice::Practice& practice = m_client->tools( ).m_practice_tools;

		if( load && result.m_ok )
			practice.bring_back( m_lead_in_attempt );
		else if( result.m_ok )
			practice.keep_with_savestate( m_lead_in_attempt );

		// and the run follows.
		if( load )
			m_takeover.loaded( result.m_ok, result.m_error );
		else
			m_takeover.kept( result.m_ok, result.m_error );
	}

	// the section's button is Stop while it is on, and Run mode has none. setting it lays the rows out again, with the
	// run's points.
	void RunPart::show_takeover_state( ) {
		settings::SettingsScreen::open_fn_t press{ };

		if( m_client->mode( ) == run_mode_t::practice )
			press = run_callback< &RunPart::switch_takeover >;

		m_client->settings( ).m_settings.set_heading_button( settings::takeover_section,
		                                                     m_takeover.on( ) ? "Stop" : "Start", press, m_client );
	}

	bool RunPart::switch_takeover( ) {
		if( m_takeover.on( ) )
			m_takeover.stop( );
		else
			m_takeover.start( );

		return true;
	}
}

#include "test_drive.h"

#include "console.h"

#include <cstring>
#include <filesystem>
#include <system_error>

// how the test mode drives a player: a drive reads its demo, starts with the next level of its map and
// follows its run each frame. how it is measured is in drive_report.cpp.
namespace p2sr::recorded_partner {
	// -- set up --

	TestDrive::~TestDrive( ) {
		remove( );
	}

	bool TestDrive::install( const test_drive_sources_t& sources ) {
		remove( );

		// what it can't do without.
		if( !sources.m_events || !sources.m_player )
			return false;

		if( !sources.m_replay.m_set_source || !sources.m_replay.m_teleport || !sources.m_replay.m_run )
			return false;

		m_sources = sources;

		// a person walks round the partner: its body never stands for it, or
		// the two could stand for each other for good.
		replay_sources_t replay_sources  = sources.m_replay;
		replay_sources.m_players_collide = []( void* ) { return false; };

		for( drive_t& drive : m_drives ) {
			drive.m_replay.set_sources( replay_sources, "test_drive" );
			drive.m_replay.set_gives_way( false );

			// it stands in for a person: it plays its run, never waiting
			// (unless told to adapt( )).
			drive.m_replay.set_exact( true );
		}

		// the events it follows.
		Events& events = *sources.m_events;
		m_installed    = events.add_listener< level_start_event_t >( &on_level_start, this ) &&
		              events.add_listener< frame_event_t >( &on_frame, this ) &&
		              events.add_listener< portal_placed_event_t >( &on_portal, this ) &&
		              events.add_listener< cm_timer_start_event_t >( &on_timer_start, this ) &&
		              events.add_listener< entity_input_event_t >( &on_input, this );

		if( !m_installed )
			remove( );

		return m_installed;
	}

	void TestDrive::remove( ) {
		stop( );

		if( m_sources.m_events )
			m_sources.m_events->remove_listeners( this );

		for( drive_t& drive : m_drives )
			drive.m_replay.set_sources( { }, "test_drive" );

		m_installed = false;
		m_sources   = { };
	}

	// -- what the test asks for --

	bool TestDrive::drive( std::int32_t slot, const std::string& path, std::int32_t run_ticks,
	                       const std::string& other ) {
		if( !m_installed || ( slot != 0 && slot != 1 ) ) {
			console_print( "[p2sr] test_drive: player %d can't be driven (0 or 1)\n", slot );
			return false;
		}

		std::error_code error;

		if( !std::filesystem::is_regular_file( std::filesystem::u8path( path ), error ) ) {
			console_print( "[p2sr] test_drive: no demo at %s, so player %d isn't driven\n", path.c_str( ), slot );
			return false;
		}

		run_files_t files{ };
		files.m_path  = path;
		files.m_other = other;
		files.m_ticks = run_ticks;

		// only a drive with a body has links, which need the game's maps.
		if( m_adapt && m_sources.m_game_root )
			files.m_game_root = m_sources.m_game_root( );

		// read on a thread of its own.
		drive_t& drive = m_drives[ slot ];
		drive.m_replay.load( files, slot );
		drive.m_run_ticks = run_ticks;
		drive.m_shared    = false;
		drive.m_checked   = -1;
		drive.m_compared  = { };
		console_print( "[p2sr] test_drive: player %d reads %s, its run %d ticks long%s\n", slot, path.c_str( ),
		               run_ticks, run_ticks > 0 ? "" : " (not known)" );

		return true;
	}

	bool TestDrive::hold( std::int32_t slot, std::int32_t into, std::int32_t ticks ) {
		const bool driven = m_installed && ( slot == 0 || slot == 1 );

		if( !driven || into < 0 || ticks <= 0 ) {
			console_print( "[p2sr] test_drive: player %d can't wait %d ticks at %d into its run\n", slot, ticks, into );
			return false;
		}

		drive_t& drive     = m_drives[ slot ];
		drive.m_hold_into  = into;
		drive.m_hold_ticks = ticks;

		// now, or once its demo is read.
		if( drive.m_replay.ready( ) )
			apply_hold( drive );

		return true;
	}

	void TestDrive::adapt( bool adapt ) {
		m_adapt = adapt;

		for( drive_t& drive : m_drives )
			drive.m_replay.set_exact( !adapt );

		console_print( "[p2sr] test_drive: the driven players %s\n",
		               adapt ? "have a body" : "are placed on their runs' own clocks" );
	}

	void TestDrive::swap_portals( bool swap ) {
		for( drive_t& drive : m_drives )
			drive.m_replay.set_swap_portals( swap );

		console_print( "[p2sr] test_drive: the driven players shoot each portal with %s button\n",
		               swap ? "the other" : "its own" );
	}

	void TestDrive::apply_hold( drive_t& drive ) {
		if( drive.m_hold_into < 0 )
			return;

		const std::int32_t tick = drive.m_replay.demo( ).m_run_start + drive.m_hold_into;
		drive.m_replay.hold( tick, drive.m_hold_ticks );
		console_print( "[p2sr] test_drive: player %d waits %d ticks at run tick %d (%d into the run)\n",
		               drive.m_replay.slot( ), drive.m_hold_ticks, tick, drive.m_hold_into );
		drive.m_hold_into = -1;
	}

	void TestDrive::stop( ) {
		for( drive_t& drive : m_drives ) {
			if( drive.m_replay.started( ) && !drive.m_compared.m_reported )
				report( drive );

			if( drive.m_replay.slot( ) >= 0 )
				console_print( "[p2sr] test_drive: player %d has its own controls again\n", drive.m_replay.slot( ) );

			drive.m_replay.clear( );
			drive.m_run_ticks = 0;
			drive.m_shared    = false;
		}
	}

	// -- a drive's start --

	namespace {
		const char* player_name( robot_t robot ) noexcept {
			if( robot == robot_t::blue )
				return "blue";

			return robot == robot_t::orange ? "orange" : "single player";
		}
	}

	void TestDrive::take( drive_t& drive ) {
		const std::int32_t slot = drive.m_replay.slot( );

		if( !drive.m_replay.take( ) ) {
			console_print( "[p2sr] test_drive: player %d's demo couldn't be read as a demo with inputs and positions, "
			               "so it isn't driven\n",
			               slot );
			drive.m_replay.clear( );
			return;
		}

		// what was read.
		const replay_demo_t& demo   = drive.m_replay.demo( );
		const char*          runner = demo.m_runner[ 0 ] ? demo.m_runner : "a runner";
		const char*          start  = demo.m_timer_start >= 0 ? "its timer's start" : "no timer in the demo";

		console_print( "[p2sr] test_drive: player %d plays %s's demo of %s (%s) from the next level start of it: %zu "
		               "commands, its run from server tick %d (%s) to %d, "
		               "its commands %d ticks late, %zu pings and taunts, %zu drops\n",
		               slot, runner, demo.m_map, player_name( demo.m_robot ), demo.m_commands.size( ), demo.m_run_start,
		               start, drive.m_replay.last_command( ), demo.m_lag > 0 ? demo.m_lag : 0, demo.m_signals.size( ),
		               demo.m_drops.size( ) );
		apply_hold( drive );
	}

	// a drive starts on its demo's map and lets go on any other. the
	// recorded partner's player stays the partner's.
	void TestDrive::begin( drive_t& drive, const level_start_event_t& event ) {
		Replay&            replay = drive.m_replay;
		const std::int32_t slot   = replay.slot( );

		if( replay.done( ) )
			take( drive );

		if( !replay.ready( ) ) {
			if( slot >= 0 )
				console_print( "[p2sr] test_drive: player %d's demo isn't read yet at the level's start, so it waits "
				               "for the next one\n",
				               slot );

			return;
		}

		// is this its map, and its player free?
		if( !event.m_map || std::strcmp( event.m_map, replay.demo( ).m_map ) != 0 ) {
			replay.release( );
			return;
		}

		if( m_sources.m_partner_slot && m_sources.m_partner_slot( m_sources.m_replay.m_context ) == slot ) {
			console_print( "[p2sr] test_drive: player %d is the recorded partner's, so it isn't driven\n", slot );
			replay.release( );
			return;
		}

		// from here, or from where our timer starts.
		const bool waits = m_sources.m_run_start_waits && m_sources.m_run_start_waits( m_sources.m_replay.m_context );

		if( !replay.start( waits ? starts_later : event.m_tick ) ) {
			console_print( "[p2sr] test_drive: player %d's controls can't be taken over in this game, so it isn't "
			               "driven\n",
			               slot );
			replay.clear( );
			return;
		}

		// nothing is measured yet.
		drive.m_checked     = -1;
		drive.m_compared    = { };
		drive.m_time        = 0.0f;
		drive.m_drawn       = -1.0;
		drive.m_server_tick = -1;
		drive.m_frames.clear( );
		drive.m_frames.reserve( max_frames );
		console_print( "[p2sr] test_drive: player %d drives from level start tick %d, the run's server tick %d\n", slot,
		               event.m_tick, replay.demo( ).m_run_start );
	}

	// without the run's time, the recorded partner's clock when it plays the
	// same run on the map and had the run's timer last (take_timer).
	void TestDrive::share_clock( drive_t& drive, const char* map ) {
		if( drive.m_shared || drive.m_run_ticks > 0 )
			return;

		// the partner's, once it plays there.
		std::int32_t run_start{ };
		std::int32_t timer_seen{ };
		std::int32_t last_command{ };

		if( !m_sources.m_partner_clock ||
		    !m_sources.m_partner_clock( m_sources.m_replay.m_context, map, run_start, timer_seen, last_command ) )
			return;

		drive.m_shared = true;

		// does it know the start any better, and is it of the same run?
		const replay_demo_t& demo = drive.m_replay.demo( );

		if( demo.m_timer_start >= 0 && ( timer_seen <= demo.m_timer_seen || run_start == demo.m_run_start ) )
			return;

		if( !same_run( drive.m_replay.last_command( ), last_command ) ) {
			console_print( "[p2sr] test_drive: player %d's demo isn't of the recorded partner's run (last commands at "
			               "%d and %d), so it keeps its own start\n",
			               drive.m_replay.slot( ), drive.m_replay.last_command( ), last_command );
			return;
		}

		console_print( "[p2sr] test_drive: player %d's run starts with the recorded partner's at server tick %d (its "
		               "own was %d)\n",
		               drive.m_replay.slot( ), run_start, drive.m_replay.demo( ).m_run_start );
		drive.m_replay.set_run_start( run_start );
	}

	// -- the events --

	void TestDrive::on_level_start( void* context, const level_start_event_t& event ) {
		auto& test_drive = *static_cast< TestDrive* >( context );

		for( drive_t& drive : test_drive.m_drives )
			test_drive.begin( drive, event );
	}

	void TestDrive::on_frame( void* context, const frame_event_t& event ) {
		auto& test_drive = *static_cast< TestDrive* >( context );

		if( !event.m_state )
			return;

		for( drive_t& drive : test_drive.m_drives )
			test_drive.play( drive, *event.m_state, event.m_frame_time );
	}

	// one frame of a drive.
	void TestDrive::play( drive_t& drive, const game_state_t& state, float frame_time ) {
		Replay& replay  = drive.m_replay;
		void*   context = m_sources.m_replay.m_context;

		if( replay.done( ) )
			take( drive );

		if( !replay.started( ) || !replay.ready( ) )
			return;

		// the run's clock.
		share_clock( drive, state.m_map );

		if( m_sources.m_timer_ticks )
			replay.timer_ticks( state.m_tick, m_sources.m_timer_ticks( context ) );

		// once a server tick, the player against the run.
		const player_state_t player = m_sources.m_player( context, replay.slot( ) );
		drive.m_time += frame_time;

		if( state.m_tick != drive.m_last_compared && replay.fell( ) == body_reason_t::none ) {
			check( drive, state.m_tick, player );
			compare( drive, state.m_tick, player );
			drive.m_last_compared = state.m_tick;
		}

		// its shots wait for the other player going into their pair, as
		// the partner's do.
		replay.watch( m_sources.m_player( context, 1 - replay.slot( ) ) );

		const follow_t followed = replay.follow( state.m_tick, player );

		if( followed == follow_t::failed ) {
			console_print( "[p2sr] test_drive: player %d can't be placed on its run in this game, so its drive "
			               "stopped\n",
			               replay.slot( ) );
			return;
		}

		// the frame drawn last, and the view for the next.
		sample( drive, state.m_tick, player );
		drive.m_drawn = replay.view( state.m_tick, frame_time );

		if( followed == follow_t::ended ) {
			console_print( "[p2sr] test_drive: player %d's run has ended at %.1f %.1f %.1f (%u teleports, %u drops "
			               "placed)\n",
			               replay.slot( ), static_cast< double >( player.m_position.m_x ),
			               static_cast< double >( player.m_position.m_y ),
			               static_cast< double >( player.m_position.m_z ), replay.jumps( ), replay.placed_drops( ) );
			report( drive );
		}
	}

	// the run's time is ours: it starts where our timer starts.
	void TestDrive::on_timer_start( void* context, const cm_timer_start_event_t& event ) {
		auto& test_drive = *static_cast< TestDrive* >( context );

		for( drive_t& drive : test_drive.m_drives ) {
			if( drive.m_replay.started( ) && drive.m_replay.ready( ) )
				drive.m_replay.timer_started( event.m_tick );
		}
	}

	void TestDrive::on_portal( void* context, const portal_placed_event_t& event ) {
		auto& test_drive = *static_cast< TestDrive* >( context );

		for( drive_t& drive : test_drive.m_drives )
			drive.m_replay.portal( event );
	}

	// what a driven player's run did, heard in our game.
	void TestDrive::on_input( void* context, const entity_input_event_t& event ) {
		auto& test_drive = *static_cast< TestDrive* >( context );

		for( drive_t& drive : test_drive.m_drives )
			drive.m_replay.heard( event.m_target_name, event.m_input_name, event.m_parameter, event.m_tick );
	}
}

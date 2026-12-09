#include "test_drive.h"

#include "console.h"
#include "recorded_partner.h"

#include <cmath>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <system_error>

namespace p2sr::recorded_partner {
	bool same_run( std::int32_t last_command, std::int32_t other_last_command ) noexcept {
		return std::abs( last_command - other_last_command ) <= same_run_ticks;
	}

	bool crouched_near( const std::vector< demos::runner_state_t >& runner, std::int32_t tick ) noexcept {
		for( std::int32_t near = tick - crouch_ticks; near <= tick + crouch_ticks; ++near ) {
			const demos::runner_state_t* state = demos::runner_at( runner, near );
			if( state && state->m_ducked )
				return true;
		}
		return false;
	}

	TestDrive::~TestDrive( ) {
		remove( );
	}

	bool TestDrive::install( const test_drive_sources_t& sources ) {
		remove( );
		if( !sources.m_events || !sources.m_player || !sources.m_replay.m_set_source || !sources.m_replay.m_teleport || !sources.m_replay.m_run )
			return false;

		m_sources = sources;
		for( drive_t& drive : m_drives )
			drive.m_replay.set_sources( sources.m_replay, "test_drive" );
		Events& events = *sources.m_events;
		m_installed    = events.add_listener< level_start_event_t >( &on_level_start, this ) && events.add_listener< frame_event_t >( &on_frame, this ) &&
		              events.add_listener< portal_placed_event_t >( &on_portal, this ) && events.add_listener< cm_timer_start_event_t >( &on_timer_start, this );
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

	bool TestDrive::drive( std::int32_t slot, const std::string& path, std::int32_t run_ticks ) {
		std::error_code error;
		if( !m_installed || ( slot != 0 && slot != 1 ) ) {
			console_print( "[p2sr] test_drive: player %d can't be driven (0 or 1)\n", slot );
			return false;
		}
		if( !std::filesystem::is_regular_file( std::filesystem::u8path( path ), error ) ) {
			console_print( "[p2sr] test_drive: no demo at %s, so player %d isn't driven\n", path.c_str( ), slot );
			return false;
		}

		drive_t& drive = m_drives[ slot ];
		drive.m_replay.load( path, slot, run_ticks );
		drive.m_run_ticks = run_ticks;
		drive.m_shared    = false;
		drive.m_checked   = -1;
		drive.m_compared  = { };
		console_print( "[p2sr] test_drive: player %d reads %s, its run %d ticks long%s\n", slot, path.c_str( ), run_ticks, run_ticks > 0 ? "" : " (not known)" );
		return true;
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

	void TestDrive::take( drive_t& drive ) {
		const std::int32_t slot = drive.m_replay.slot( );
		if( !drive.m_replay.take( ) ) {
			console_print( "[p2sr] test_drive: player %d's demo couldn't be read as a demo with inputs and positions, so it isn't driven\n", slot );
			drive.m_replay.clear( );
			return;
		}

		const replay_demo_t& demo  = drive.m_replay.demo( );
		const char*          robot = demo.m_robot == robot_t::blue ? "blue" : demo.m_robot == robot_t::orange ? "orange"
		                                                                                                      : "single player";
		console_print( "[p2sr] test_drive: player %d plays %s's demo of %s (%s) from the next level start of it: %zu commands, its run from server tick %d (%s) to %d, "
		               "its commands %d ticks late, %zu pings and taunts, %zu drops\n",
		               slot, demo.m_runner[ 0 ] ? demo.m_runner : "a runner", demo.m_map, robot, demo.m_commands.size( ), demo.m_run_start,
		               demo.m_timer_start >= 0 ? "its timer's start" : "no timer in the demo", drive.m_replay.last_command( ), demo.m_lag > 0 ? demo.m_lag : 0,
		               demo.m_signals.size( ), demo.m_drops.size( ) );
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
				console_print( "[p2sr] test_drive: player %d's demo isn't read yet at the level's start, so it waits for the next one\n", slot );
			return;
		}
		if( !event.m_map || std::strcmp( event.m_map, replay.demo( ).m_map ) != 0 ) {
			replay.release( );
			return;
		}
		if( m_sources.m_partner_slot && m_sources.m_partner_slot( m_sources.m_replay.m_context ) == slot ) {
			console_print( "[p2sr] test_drive: player %d is the recorded partner's, so it isn't driven\n", slot );
			replay.release( );
			return;
		}
		if( !replay.start( event.m_tick ) ) {
			console_print( "[p2sr] test_drive: player %d's controls can't be taken over in this game, so it isn't driven\n", slot );
			replay.clear( );
			return;
		}
		drive.m_checked  = -1;
		drive.m_compared = { };
		console_print( "[p2sr] test_drive: player %d drives from level start tick %d, the run's server tick %d\n", slot, event.m_tick, replay.demo( ).m_run_start );
	}

	// without the run's time, the recorded partner's clock when it plays the
	// same run on the map.
	void TestDrive::share_clock( drive_t& drive, const char* map ) {
		std::int32_t run_start{ }, last_command{ };
		if( drive.m_shared || drive.m_run_ticks > 0 || drive.m_replay.demo( ).m_timer_start >= 0 || !m_sources.m_partner_clock || !m_sources.m_partner_clock( m_sources.m_replay.m_context, map, run_start, last_command ) )
			return;

		drive.m_shared = true;
		if( !same_run( drive.m_replay.last_command( ), last_command ) ) {
			console_print( "[p2sr] test_drive: player %d's demo isn't of the recorded partner's run (last commands at %d and %d), so it keeps its own start\n",
			               drive.m_replay.slot( ), drive.m_replay.last_command( ), last_command );
			return;
		}
		console_print( "[p2sr] test_drive: player %d's run starts with the recorded partner's at server tick %d (its own first packet's %d)\n", drive.m_replay.slot( ),
		               run_start, drive.m_replay.demo( ).m_run_start );
		drive.m_replay.set_run_start( run_start );
	}

	// every check_ticks of the run, where the player is against where the
	// run had it, for the game tests to compare.
	void TestDrive::check( drive_t& drive, std::int32_t server_tick, const player_state_t& player ) {
		const Replay&      replay = drive.m_replay;
		const std::int32_t tick   = run_tick_for( server_tick, replay.start_tick( ), replay.demo( ).m_run_start );
		const std::int32_t into   = tick - replay.demo( ).m_run_start;
		path_t             path{ };
		if( !player.m_known || into < 0 || into / check_ticks == drive.m_checked || tick > replay.last_command( ) || !path_at( replay.demo( ).m_moments, tick, path ) )
			return;

		drive.m_checked    = into / check_ticks;
		const vector_t off = { player.m_position.m_x - path.m_position.m_x, player.m_position.m_y - path.m_position.m_y, player.m_position.m_z - path.m_position.m_z };
		console_print( "[p2sr] test_drive: player %d at run tick %d (%d in) is at %.1f %.1f %.1f, the run's at %.1f %.1f %.1f, %.1f units off\n", replay.slot( ), tick, into,
		               static_cast< double >( player.m_position.m_x ), static_cast< double >( player.m_position.m_y ), static_cast< double >( player.m_position.m_z ),
		               static_cast< double >( path.m_position.m_x ), static_cast< double >( path.m_position.m_y ), static_cast< double >( path.m_position.m_z ),
		               static_cast< double >( std::sqrt( off.m_x * off.m_x + off.m_y * off.m_y + off.m_z * off.m_z ) ) );
	}

	// each frame: the view this client shows against what the run's player
	// saw at the tick, and the player's crouch against the run's.
	void TestDrive::compare( drive_t& drive, std::int32_t server_tick, const player_state_t& player ) {
		const Replay&        replay = drive.m_replay;
		const replay_demo_t& demo   = replay.demo( );
		const std::int32_t   tick   = run_tick_for( server_tick, replay.start_tick( ), demo.m_run_start );
		if( !player.m_known || tick < demo.m_run_start || tick > replay.last_command( ) )
			return;

		comparison_t& compared = drive.m_compared;
		vector_t      shown{ }, seen{ };
		if( m_sources.m_view && m_sources.m_view( m_sources.m_replay.m_context, replay.slot( ), shown ) &&
		    view_at( demo.m_commands, demo.m_moments, demo.m_lag > 0 ? demo.m_lag : 0, tick, seen ) ) {
			const float apart = view_apart( shown, seen );
			++compared.m_views;
			compared.m_view_total += static_cast< double >( apart );
			compared.m_view_most = apart > compared.m_view_most ? apart : compared.m_view_most;
			compared.m_views_off += apart > view_tolerance ? 1u : 0u;
		}

		if( demo.m_runner_states.empty( ) )
			return;
		const bool run_crouched = crouched_near( demo.m_runner_states, tick );
		const bool extra        = player.m_ducked && !run_crouched;
		compared.m_crouches += player.m_ducked ? 1u : 0u;
		compared.m_extra += extra ? 1u : 0u;
		const demos::runner_state_t* run = demos::runner_at( demo.m_runner_states, tick );
		compared.m_missed += !player.m_ducked && run && run->m_ducked ? 1u : 0u;
		if( extra && !compared.m_extra_before && compared.m_extra_crouches++ < crouch_prints )
			console_print( "[p2sr] test_drive: player %d crouched at run tick %d (%s, at %.1f %.1f %.1f) where the run's player wasn't (%s)\n", replay.slot( ), tick,
			               player.m_grounded ? "on the ground" : "in the air", static_cast< double >( player.m_position.m_x ), static_cast< double >( player.m_position.m_y ),
			               static_cast< double >( player.m_position.m_z ), run && run->m_grounded ? "on the ground" : "in the air" );
		compared.m_extra_before = extra;
	}

	// once a drive, when its run ends or it stops (a run's flags come before
	// its demo's last command).
	void TestDrive::report( drive_t& drive ) {
		const Replay& replay   = drive.m_replay;
		comparison_t& compared = drive.m_compared;
		compared.m_reported    = true;
		console_print( "[p2sr] test_drive: player %d's view against the run's: %u frames, %.3f degrees apart at most, %.3f on average, %u further than %.1f\n", replay.slot( ),
		               compared.m_views, static_cast< double >( compared.m_view_most ),
		               compared.m_views > 0 ? compared.m_view_total / static_cast< double >( compared.m_views ) : 0.0, compared.m_views_off,
		               static_cast< double >( view_tolerance ) );
		console_print( "[p2sr] test_drive: player %d's crouch against the run's: crouched %u frames, %u of them (%u times) where the run's player wasn't within %d ticks, "
		               "not crouched %u frames where it was\n",
		               replay.slot( ), compared.m_crouches, compared.m_extra, compared.m_extra_crouches, crouch_ticks, compared.m_missed );
	}

	void TestDrive::on_level_start( void* context, const level_start_event_t& event ) {
		auto& test_drive = *static_cast< TestDrive* >( context );
		for( drive_t& drive : test_drive.m_drives )
			test_drive.begin( drive, event );
	}

	void TestDrive::on_frame( void* context, const frame_event_t& event ) {
		auto& test_drive = *static_cast< TestDrive* >( context );
		if( !event.m_state )
			return;

		const game_state_t& state = *event.m_state;
		for( drive_t& drive : test_drive.m_drives ) {
			Replay& replay = drive.m_replay;
			if( replay.done( ) )
				test_drive.take( drive );
			if( !replay.started( ) || !replay.ready( ) )
				continue;
			test_drive.share_clock( drive, state.m_map );
			if( test_drive.m_sources.m_timer_ticks )
				replay.timer_ticks( state.m_tick, test_drive.m_sources.m_timer_ticks( test_drive.m_sources.m_replay.m_context ) );
			const player_state_t player = test_drive.m_sources.m_player( test_drive.m_sources.m_replay.m_context, replay.slot( ) );
			if( state.m_tick != drive.m_last_compared ) {
				test_drive.check( drive, state.m_tick, player );
				test_drive.compare( drive, state.m_tick, player );
				drive.m_last_compared = state.m_tick;
			}
			if( replay.follow( state.m_tick, player, default_reach, true ) == follow_t::ended ) {
				console_print( "[p2sr] test_drive: player %d's run has ended at %.1f %.1f %.1f (%u pull-backs, %u hard syncs, %u drops placed)\n", replay.slot( ),
				               static_cast< double >( player.m_position.m_x ), static_cast< double >( player.m_position.m_y ),
				               static_cast< double >( player.m_position.m_z ), replay.pull_backs( ), replay.hard_syncs( ), replay.placed_drops( ) );
				test_drive.report( drive );
			}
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
		const auto& test_drive = *static_cast< const TestDrive* >( context );
		for( const drive_t& drive : test_drive.m_drives )
			drive.m_replay.portal( event );
	}
}

#include "test_drive.h"

#include "console.h"
#include "files.h"
#include "recorded_partner.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <system_error>

namespace p2sr::recorded_partner {
	namespace {
		// two places are no further apart than reach, in units.
		bool within( const vector_t& one, const vector_t& other, float reach ) noexcept {
			const float x = one.m_x - other.m_x, y = one.m_y - other.m_y, z = one.m_z - other.m_z;
			return x * x + y * y + z * z <= reach * reach;
		}

		// seen from above, a place is no further than reach from the line
		// between two others.
		bool near_line( const vector_t& place, const vector_t& from, const vector_t& to, float reach ) noexcept {
			const float x = to.m_x - from.m_x, y = to.m_y - from.m_y, length = x * x + y * y;
			const float part =
			    length > 0.0f
			        ? std::clamp( ( ( place.m_x - from.m_x ) * x + ( place.m_y - from.m_y ) * y ) / length, 0.0f, 1.0f )
			        : 0.0f;
			const float off_x = from.m_x + x * part - place.m_x, off_y = from.m_y + y * part - place.m_y;

			return off_x * off_x + off_y * off_y <= reach * reach;
		}

		// the run's view turned faster than turning_speed over the step of
		// 1/motion_rate s before frames[ first ] and the one after
		// frames[ last ]: a still view between them was in a turn, not at
		// its end.
		bool run_turning( const frame_sample_t* frames, std::size_t count, std::size_t first,
		                  std::size_t last ) noexcept {
			std::size_t before = first, after = last;

			while( before > 0 && frames[ first ].m_time - frames[ before - 1 ].m_time <= 1.0f / motion_rate )
				--before;

			while( after + 1 < count && frames[ after + 1 ].m_time - frames[ last ].m_time <= 1.0f / motion_rate )
				++after;

			const auto turning = [ & ]( std::size_t from, std::size_t to ) {
				const float time = frames[ to ].m_time - frames[ from ].m_time;
				return time > 0.0f &&
				       view_apart( frames[ to ].m_run_view, frames[ from ].m_run_view ) / time > turning_speed;
			};

			return turning( before, first ) && turning( last, after );
		}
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

		if( !sources.m_events || !sources.m_player || !sources.m_replay.m_set_source || !sources.m_replay.m_teleport ||
		    !sources.m_replay.m_run )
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

	bool TestDrive::drive( std::int32_t slot, const std::string& path, std::int32_t run_ticks,
	                       const std::string& other ) {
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
		drive.m_replay.load( path, slot, run_ticks, other,
		                     m_adapt && m_sources.m_game_root ? m_sources.m_game_root( ) : std::string{ } );
		drive.m_run_ticks = run_ticks;
		drive.m_shared    = false;
		drive.m_checked   = -1;
		drive.m_compared  = { };
		console_print( "[p2sr] test_drive: player %d reads %s, its run %d ticks long%s\n", slot, path.c_str( ),
		               run_ticks, run_ticks > 0 ? "" : " (not known)" );

		return true;
	}

	bool TestDrive::hold( std::int32_t slot, std::int32_t into, std::int32_t ticks ) {
		if( !m_installed || ( slot != 0 && slot != 1 ) || into < 0 || ticks <= 0 ) {
			console_print( "[p2sr] test_drive: player %d can't wait %d ticks at %d into its run\n", slot, ticks, into );
			return false;
		}

		drive_t& drive     = m_drives[ slot ];
		drive.m_hold_into  = into;
		drive.m_hold_ticks = ticks;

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

	void TestDrive::take( drive_t& drive ) {
		const std::int32_t slot = drive.m_replay.slot( );

		if( !drive.m_replay.take( ) ) {
			console_print( "[p2sr] test_drive: player %d's demo couldn't be read as a demo with inputs and positions, "
			               "so it isn't driven\n",
			               slot );
			drive.m_replay.clear( );
			return;
		}

		const replay_demo_t& demo  = drive.m_replay.demo( );
		const char*          robot = demo.m_robot == robot_t::blue     ? "blue"
		                             : demo.m_robot == robot_t::orange ? "orange"
		                                                               : "single player";

		console_print( "[p2sr] test_drive: player %d plays %s's demo of %s (%s) from the next level start of it: %zu "
		               "commands, its run from server tick %d (%s) to %d, "
		               "its commands %d ticks late, %zu pings and taunts, %zu drops\n",
		               slot, demo.m_runner[ 0 ] ? demo.m_runner : "a runner", demo.m_map, robot,
		               demo.m_commands.size( ), demo.m_run_start,
		               demo.m_timer_start >= 0 ? "its timer's start" : "no timer in the demo",
		               drive.m_replay.last_command( ), demo.m_lag > 0 ? demo.m_lag : 0, demo.m_signals.size( ),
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

		if( !event.m_map || std::strcmp( event.m_map, replay.demo( ).m_map ) != 0 ) {
			replay.release( );
			return;
		}

		if( m_sources.m_partner_slot && m_sources.m_partner_slot( m_sources.m_replay.m_context ) == slot ) {
			console_print( "[p2sr] test_drive: player %d is the recorded partner's, so it isn't driven\n", slot );
			replay.release( );
			return;
		}

		if( !replay.start( m_sources.m_run_start_waits && m_sources.m_run_start_waits( m_sources.m_replay.m_context )
		                       ? starts_later
		                       : event.m_tick ) ) {
			console_print(
			    "[p2sr] test_drive: player %d's controls can't be taken over in this game, so it isn't driven\n",
			    slot );
			replay.clear( );
			return;
		}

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
		std::int32_t run_start{ }, timer_seen{ }, last_command{ };

		if( drive.m_shared || drive.m_run_ticks > 0 || !m_sources.m_partner_clock ||
		    !m_sources.m_partner_clock( m_sources.m_replay.m_context, map, run_start, timer_seen, last_command ) )
			return;

		drive.m_shared = true;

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

	// every check_ticks of the run, where the player is against where the
	// run had it, for the game tests to compare.
	void TestDrive::check( drive_t& drive, std::int32_t server_tick, const player_state_t& player ) {
		const Replay&      replay = drive.m_replay;
		const std::int32_t tick   = replay.player_tick( server_tick );
		const std::int32_t into   = tick - replay.demo( ).m_run_start;
		path_t             path{ };

		if( !player.m_known || into < 0 || into / check_ticks == drive.m_checked || tick > replay.last_command( ) ||
		    !path_at( replay.demo( ).m_moments, tick, path ) )
			return;

		drive.m_checked = into / check_ticks;

		const vector_t off = { player.m_position.m_x - path.m_position.m_x, player.m_position.m_y - path.m_position.m_y,
		                       player.m_position.m_z - path.m_position.m_z };
		console_print(
		    "[p2sr] test_drive: player %d at run tick %d (%d in) is at %.1f %.1f %.1f, the run's at %.1f %.1f %.1f, "
		    "%.1f units off\n",
		    replay.slot( ), tick, into, static_cast< double >( player.m_position.m_x ),
		    static_cast< double >( player.m_position.m_y ), static_cast< double >( player.m_position.m_z ),
		    static_cast< double >( path.m_position.m_x ), static_cast< double >( path.m_position.m_y ),
		    static_cast< double >( path.m_position.m_z ),
		    static_cast< double >( std::sqrt( off.m_x * off.m_x + off.m_y * off.m_y + off.m_z * off.m_z ) ) );
	}

	// each server tick: how the player's height against its run changed
	// since the tick before (a steady drive keeps it), and its crouch
	// against the run's.
	void TestDrive::compare( drive_t& drive, std::int32_t server_tick, const player_state_t& player ) {
		const Replay&        replay   = drive.m_replay;
		const replay_demo_t& demo     = replay.demo( );
		const std::int32_t   tick     = run_tick_for( server_tick, replay.start_tick( ), demo.m_run_start );
		comparison_t&        compared = drive.m_compared;
		path_t               path{ };

		if( !player.m_known || tick < demo.m_run_start || tick > replay.last_command( ) )
			return;

		if( path_at( demo.m_moments, replay.player_tick( server_tick ), path ) && !path.m_portal ) {
			const float height = player.m_position.m_z - path.m_position.m_z;
			const float moved  = std::fabs( height - compared.m_height_before );

			if( compared.m_height_known && moved < height_step ) {
				++compared.m_heights;
				compared.m_height_total += static_cast< double >( moved * moved );
				compared.m_height_most = std::max( compared.m_height_most, moved );
			}

			compared.m_height_before = height;
			compared.m_height_known  = true;
		} else
			compared.m_height_known = false;

		if( demo.m_runner_states.empty( ) )
			return;

		const bool run_crouched = crouched_near( demo.m_runner_states, tick );
		const bool extra        = player.m_ducked && !run_crouched;

		compared.m_crouches += player.m_ducked ? 1u : 0u;
		compared.m_extra += extra ? 1u : 0u;

		const demos::runner_state_t* run = demos::runner_at( demo.m_runner_states, tick );
		compared.m_missed += !player.m_ducked && run && run->m_ducked ? 1u : 0u;

		if( extra && !compared.m_extra_before && compared.m_extra_crouches++ < crouch_prints )
			console_print( "[p2sr] test_drive: player %d crouched at run tick %d (%s, at %.1f %.1f %.1f) where the "
			               "run's player wasn't (%s)\n",
			               replay.slot( ), tick, player.m_grounded ? "on the ground" : "in the air",
			               static_cast< double >( player.m_position.m_x ),
			               static_cast< double >( player.m_position.m_y ),
			               static_cast< double >( player.m_position.m_z ),
			               run && run->m_grounded ? "on the ground" : "in the air" );

		compared.m_extra_before = extra;
	}

	// each frame of the run: the eye and view this client drew last frame
	// against the run's where the client drew it (drive.m_drawn), the
	// player on the server and which of its commands it ran, for the
	// comparison and the frame log.
	void TestDrive::sample( drive_t& drive, std::int32_t server_tick, const player_state_t& player ) {
		const Replay&        replay = drive.m_replay;
		const replay_demo_t& demo   = replay.demo( );
		frame_sample_t       frame{ drive.m_time,      server_tick, replay.player_tick( server_tick ),
                              drive.m_drawn,     { },         { },
                              player.m_position, { },         { },
                              player.m_ducked,   false };
		path_t               path{ };

		if( server_tick != drive.m_server_tick ) {
			drive.m_server_before = drive.m_server_now;
			drive.m_server_now    = player.m_position;
			drive.m_server_tick   = server_tick;
		}

		if( !m_sources.m_drawn || drive.m_drawn < 0.0 || !player.m_known ||
		    !m_sources.m_drawn( m_sources.m_replay.m_context, replay.slot( ), frame.m_eye, frame.m_view ) ||
		    !path_at( demo.m_moments, drive.m_drawn, path ) ||
		    !view_at( demo.m_commands, demo.m_moments, demo.m_lag > 0 ? demo.m_lag : 0, drive.m_drawn,
		              frame.m_run_view ) )
			return;

		// the client draws its player between the last two positions it got;
		// in Solo Co-op the view drawn last is the other player's. a longer
		// step (a portal, a slow frame) can't tell them apart.
		if( !within( drive.m_server_before, player.m_position, portal_step ) ||
		    !near_line( frame.m_eye, drive.m_server_before, player.m_position, own_view ) )
			return;

		frame.m_run    = path.m_position;
		frame.m_portal = path.m_portal;

		comparison_t& compared = drive.m_compared;
		const float   apart    = view_apart( frame.m_view, frame.m_run_view );

		++compared.m_views;
		compared.m_view_total += static_cast< double >( apart );
		compared.m_view_most = std::max( apart, compared.m_view_most );
		compared.m_views_off += apart > view_tolerance ? 1u : 0u;

		if( drive.m_frames.size( ) < max_frames )
			drive.m_frames.push_back( frame );
	}

	motion_t compare_motion( const frame_sample_t* frames, std::size_t count ) noexcept {
		motion_t              motion{ };
		double                up{ }, across{ }, turn{ };
		float                 next{ };
		const frame_sample_t* before{ };

		for( std::size_t index = 0; index < count; ++index ) {
			const frame_sample_t& frame = frames[ index ];

			if( before && frame.m_time < next )
				continue;

			next = frame.m_time + 1.0f / motion_rate;

			if( !before ) {
				before = &frame;
				continue;
			}

			const frame_sample_t& from = *before;
			before                     = &frame;

			const auto  length     = []( float x, float y ) { return std::sqrt( x * x + y * y ); };
			const float run_across = length( frame.m_run.m_x - from.m_run.m_x, frame.m_run.m_y - from.m_run.m_y );

			if( frame.m_portal || from.m_portal || frame.m_time - from.m_time > 2.0f / motion_rate ||
			    !within( frame.m_run, from.m_run, portal_step ) || !within( frame.m_eye, from.m_eye, portal_step ) )
				continue;

			const float up_off =
			    std::fabs( ( frame.m_eye.m_z - from.m_eye.m_z ) - ( frame.m_run.m_z - from.m_run.m_z ) );
			const float across_off =
			    std::fabs( length( frame.m_eye.m_x - from.m_eye.m_x, frame.m_eye.m_y - from.m_eye.m_y ) - run_across );
			const float turn_off = view_apart(
			    { frame.m_view.m_x - from.m_view.m_x, frame.m_view.m_y - from.m_view.m_y, 0.0f },
			    { frame.m_run_view.m_x - from.m_run_view.m_x, frame.m_run_view.m_y - from.m_run_view.m_y, 0.0f } );

			++motion.m_steps;
			up += static_cast< double >( up_off * up_off );
			across += static_cast< double >( across_off * across_off );
			turn += static_cast< double >( turn_off * turn_off );
			motion.m_up_most     = std::max( motion.m_up_most, up_off );
			motion.m_across_most = std::max( motion.m_across_most, across_off );
			motion.m_turn_most   = std::max( motion.m_turn_most, turn_off );
			motion.m_hitches += up_off > hitch_units || across_off > hitch_units ? 1u : 0u;
		}

		// frame to frame: a still stretch between two turning frames, while
		// the run turned (the game's own view punch steps while it doesn't).
		std::size_t still_from{ count };
		float       speed_before{ };

		for( std::size_t index = 1; index < count; ++index ) {
			const frame_sample_t& from  = frames[ index - 1 ];
			const frame_sample_t& frame = frames[ index ];
			const float           time  = frame.m_time - from.m_time;

			if( time <= 0.0f || time > 2.0f / motion_rate || frame.m_portal || from.m_portal ) {
				still_from = count;
				continue;
			}

			const float turned = view_apart( frame.m_view, from.m_view );

			if( turned < still_turn ) {
				if( still_from == count && speed_before > turning_speed )
					still_from = index - 1;

				continue;
			}

			speed_before = turned / time;

			if( still_from < count && speed_before > turning_speed &&
			    run_turning( frames, count, still_from, index - 1 ) ) {
				++motion.m_holds;
				motion.m_held += from.m_time - frames[ still_from ].m_time;
			}

			still_from = count;
		}

		if( motion.m_steps > 0 ) {
			const double steps = static_cast< double >( motion.m_steps );
			motion.m_up        = static_cast< float >( std::sqrt( up / steps ) );
			motion.m_across    = static_cast< float >( std::sqrt( across / steps ) );
			motion.m_turn      = static_cast< float >( std::sqrt( turn / steps ) );
		}

		return motion;
	}

	// once a drive, when its run ends or it stops (a run's flags come before
	// its demo's last command).
	void TestDrive::report( drive_t& drive ) {
		const Replay& replay   = drive.m_replay;
		comparison_t& compared = drive.m_compared;

		compared.m_reported = true;
		console_print( "[p2sr] test_drive: player %d's drawn view against the run's where it was drawn: %u frames, "
		               "%.3f degrees apart at most, %.3f on average, %u further than %.1f\n",
		               replay.slot( ), compared.m_views, static_cast< double >( compared.m_view_most ),
		               compared.m_views > 0 ? compared.m_view_total / static_cast< double >( compared.m_views ) : 0.0,
		               compared.m_views_off, static_cast< double >( view_tolerance ) );
		console_print( "[p2sr] test_drive: player %d's height against the run's on the server: %u ticks, it changed "
		               "%.2f units a tick (root mean square), %.2f at most\n",
		               replay.slot( ), compared.m_heights,
		               compared.m_heights > 0
		                   ? std::sqrt( compared.m_height_total / static_cast< double >( compared.m_heights ) )
		                   : 0.0,
		               static_cast< double >( compared.m_height_most ) );
		console_print( "[p2sr] test_drive: player %d's crouch against the run's: crouched %u frames, %u of them (%u "
		               "times) where the run's player wasn't within %d ticks, "
		               "not crouched %u frames where it was\n",
		               replay.slot( ), compared.m_crouches, compared.m_extra, compared.m_extra_crouches, crouch_ticks,
		               compared.m_missed );

		const motion_t motion = compare_motion( drive.m_frames.data( ), drive.m_frames.size( ) );
		console_print( "[p2sr] test_drive: player %d's motion against the run's, %u steps of 1/%d s: up and down %.2f "
		               "units off (most %.2f), across %.2f (most %.2f), "
		               "turning %.2f degrees (most %.2f), %u steps more than %.0f units off; the view stood still in a "
		               "turn %u times, %.0f ms in all\n",
		               replay.slot( ), motion.m_steps, static_cast< int >( motion_rate ),
		               static_cast< double >( motion.m_up ), static_cast< double >( motion.m_up_most ),
		               static_cast< double >( motion.m_across ), static_cast< double >( motion.m_across_most ),
		               static_cast< double >( motion.m_turn ), static_cast< double >( motion.m_turn_most ),
		               motion.m_hitches, static_cast< double >( hitch_units ), motion.m_holds,
		               static_cast< double >( motion.m_held ) * 1000.0 );

		if( !m_sources.m_user_data || drive.m_frames.empty( ) )
			return;

		std::string text = "time,tick,command,drawn,eye_x,eye_y,eye_z,pitch,yaw,server_x,server_y,server_z,ducked,run_"
		                   "x,run_y,run_z,run_pitch,run_yaw,portal\n";
		char        line[ 384 ];

		for( const frame_sample_t& frame : drive.m_frames ) {
			std::snprintf( line, sizeof( line ),
			               "%.5f,%d,%d,%.4f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%d,%.3f,%.3f,%.3f,%.3f,%.3f,%d\n",
			               static_cast< double >( frame.m_time ), frame.m_tick, frame.m_command, frame.m_drawn,
			               static_cast< double >( frame.m_eye.m_x ), static_cast< double >( frame.m_eye.m_y ),
			               static_cast< double >( frame.m_eye.m_z ), static_cast< double >( frame.m_view.m_x ),
			               static_cast< double >( frame.m_view.m_y ), static_cast< double >( frame.m_server.m_x ),
			               static_cast< double >( frame.m_server.m_y ), static_cast< double >( frame.m_server.m_z ),
			               frame.m_ducked ? 1 : 0, static_cast< double >( frame.m_run.m_x ),
			               static_cast< double >( frame.m_run.m_y ), static_cast< double >( frame.m_run.m_z ),
			               static_cast< double >( frame.m_run_view.m_x ), static_cast< double >( frame.m_run_view.m_y ),
			               frame.m_portal ? 1 : 0 );
			text += line;
		}

		char path[ 64 ];
		std::snprintf( path, sizeof( path ), "/logs/test_drive_%d.csv", replay.slot( ) );

		const std::string file = std::string( m_sources.m_user_data ) + path;
		console_print( "[p2sr] test_drive: player %d's %zu frames %s %s\n", replay.slot( ), drive.m_frames.size( ),
		               write_file( file, text ) ? "written to" : "couldn't be written to", file.c_str( ) );
		drive.m_frames.clear( );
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
				replay.timer_ticks( state.m_tick,
				                    test_drive.m_sources.m_timer_ticks( test_drive.m_sources.m_replay.m_context ) );

			const player_state_t player = test_drive.m_sources.m_player( test_drive.m_sources.m_replay.m_context,
			                                                             replay.slot( ) );
			drive.m_time += event.m_frame_time;

			if( state.m_tick != drive.m_last_compared && replay.fell( ) == body_reason_t::none ) {
				test_drive.check( drive, state.m_tick, player );
				test_drive.compare( drive, state.m_tick, player );
				drive.m_last_compared = state.m_tick;
			}

			// its shots wait for the other player going into their pair, as
			// the partner's do.
			replay.watch(
			    test_drive.m_sources.m_player( test_drive.m_sources.m_replay.m_context, 1 - replay.slot( ) ) );

			const follow_t followed = replay.follow( state.m_tick, player );

			if( followed == follow_t::failed ) {
				console_print(
				    "[p2sr] test_drive: player %d can't be placed on its run in this game, so its drive stopped\n",
				    replay.slot( ) );
				continue;
			}

			test_drive.sample( drive, state.m_tick, player );
			drive.m_drawn = replay.view( state.m_tick, event.m_frame_time );

			if( followed == follow_t::ended ) {
				console_print(
				    "[p2sr] test_drive: player %d's run has ended at %.1f %.1f %.1f (%u teleports, %u drops placed)\n",
				    replay.slot( ), static_cast< double >( player.m_position.m_x ),
				    static_cast< double >( player.m_position.m_y ), static_cast< double >( player.m_position.m_z ),
				    replay.jumps( ), replay.placed_drops( ) );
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

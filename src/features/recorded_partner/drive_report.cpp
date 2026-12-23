#include "test_drive.h"

#include "console.h"
#include "files.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

// how a driven player is measured against its run: its place, height, crouch and view as it plays, and the
// report and frame log at its end.
namespace p2sr::recorded_partner {
	// -- as it plays --

	// every check_ticks of the run, where the player is against where the
	// run had it, for the game tests to compare.
	void TestDrive::check( drive_t& drive, std::int32_t server_tick, const player_state_t& player ) {
		const Replay&      replay = drive.m_replay;
		const std::int32_t tick   = replay.player_tick( server_tick );
		const std::int32_t into   = tick - replay.demo( ).m_run_start;

		// is it in its run, and is the next check due?
		if( !player.m_known || into < 0 || tick > replay.last_command( ) )
			return;

		path_t path{ };

		if( into / check_ticks == drive.m_checked || !path_at( replay.demo( ).m_moments, tick, path ) )
			return;

		drive.m_checked = into / check_ticks;

		const vector_t& at  = player.m_position;
		const vector_t& run = path.m_position;
		console_print( "[p2sr] test_drive: player %d at run tick %d (%d in) is at %.1f %.1f %.1f, the run's at %.1f "
		               "%.1f %.1f, %.1f units off\n",
		               replay.slot( ), tick, into, static_cast< double >( at.m_x ), static_cast< double >( at.m_y ),
		               static_cast< double >( at.m_z ), static_cast< double >( run.m_x ),
		               static_cast< double >( run.m_y ), static_cast< double >( run.m_z ),
		               static_cast< double >( apart( at, run ) ) );
	}

	bool crouched_near( const std::vector< demos::runner_state_t >& runner, std::int32_t tick ) noexcept {
		for( std::int32_t near = tick - crouch_ticks; near <= tick + crouch_ticks; ++near ) {
			const demos::runner_state_t* state = demos::runner_at( runner, near );

			if( state && state->m_ducked )
				return true;
		}

		return false;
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

		// its height.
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
		}
		else {
			compared.m_height_known = false;
		}

		if( demo.m_runner_states.empty( ) )
			return;

		// its crouch.
		const bool run_crouched = crouched_near( demo.m_runner_states, tick );
		const bool extra        = player.m_ducked && !run_crouched;

		compared.m_crouches += player.m_ducked ? 1u : 0u;
		compared.m_extra += extra ? 1u : 0u;

		const demos::runner_state_t* run = demos::runner_at( demo.m_runner_states, tick );
		compared.m_missed += !player.m_ducked && run && run->m_ducked ? 1u : 0u;

		// the first of the crouches the run didn't have are printed.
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

	namespace {
		// two places are no further apart than reach, in units.
		bool within( const vector_t& one, const vector_t& other, float reach ) noexcept {
			const float x = one.m_x - other.m_x;
			const float y = one.m_y - other.m_y;
			const float z = one.m_z - other.m_z;

			return x * x + y * y + z * z <= reach * reach;
		}

		// seen from above, a place is no further than reach from the line
		// between two others.
		bool near_line( const vector_t& place, const vector_t& from, const vector_t& to, float reach ) noexcept {
			const float x      = to.m_x - from.m_x;
			const float y      = to.m_y - from.m_y;
			const float length = x * x + y * y;

			// the nearest point of the line.
			float part = 0.0f;

			if( length > 0.0f )
				part = std::clamp( ( ( place.m_x - from.m_x ) * x + ( place.m_y - from.m_y ) * y ) / length, 0.0f,
				                   1.0f );

			const float off_x = from.m_x + x * part - place.m_x;
			const float off_y = from.m_y + y * part - place.m_y;

			return off_x * off_x + off_y * off_y <= reach * reach;
		}
	}

	// each frame of the run: the eye and view this client drew last frame
	// against the run's where the client drew it (drive.m_drawn), the
	// player on the server and which of its commands it ran, for the
	// comparison and the frame log.
	void TestDrive::sample( drive_t& drive, std::int32_t server_tick, const player_state_t& player ) {
		const Replay&        replay = drive.m_replay;
		const replay_demo_t& demo   = replay.demo( );

		frame_sample_t frame{ };
		frame.m_time    = drive.m_time;
		frame.m_tick    = server_tick;
		frame.m_command = replay.player_tick( server_tick );
		frame.m_drawn   = drive.m_drawn;
		frame.m_server  = player.m_position;
		frame.m_ducked  = player.m_ducked;

		// where the server had it, now and before.
		if( server_tick != drive.m_server_tick ) {
			drive.m_server_before = drive.m_server_now;
			drive.m_server_now    = player.m_position;
			drive.m_server_tick   = server_tick;
		}

		// what the client drew, and the run there.
		if( !m_sources.m_drawn || drive.m_drawn < 0.0 || !player.m_known )
			return;

		if( !m_sources.m_drawn( m_sources.m_replay.m_context, replay.slot( ), frame.m_eye, frame.m_view ) )
			return;

		path_t             path{ };
		const std::int32_t lag = demo.m_lag > 0 ? demo.m_lag : 0;

		if( !path_at( demo.m_moments, drive.m_drawn, path ) ||
		    !view_at( demo.m_commands, demo.m_moments, lag, drive.m_drawn, frame.m_run_view ) )
			return;

		// the client draws its player between the last two positions it got;
		// in Solo Co-op the view drawn last is the other player's. a longer
		// step (a portal, a slow frame) can't tell them apart.
		if( !within( drive.m_server_before, player.m_position, portal_step ) ||
		    !near_line( frame.m_eye, drive.m_server_before, player.m_position, own_view ) )
			return;

		frame.m_run    = path.m_position;
		frame.m_portal = path.m_portal;

		// how far apart are the two views?
		comparison_t& compared = drive.m_compared;
		const float   apart    = view_apart( frame.m_view, frame.m_run_view );

		++compared.m_views;
		compared.m_view_total += static_cast< double >( apart );
		compared.m_view_most = std::max( apart, compared.m_view_most );
		compared.m_views_off += apart > view_tolerance ? 1u : 0u;

		// and one for the frame log.
		if( drive.m_frames.size( ) < max_frames )
			drive.m_frames.push_back( frame );
	}

	// -- its drawn motion --

	namespace {
		float length_of( float x, float y ) noexcept {
			return std::sqrt( x * x + y * y );
		}

		// a step of a drive's frames crosses a portal, or is too long to compare.
		bool step_breaks( const frame_sample_t& from, const frame_sample_t& frame ) noexcept {
			if( frame.m_portal || from.m_portal || frame.m_time - from.m_time > 2.0f / motion_rate )
				return true;

			return !within( frame.m_run, from.m_run, portal_step ) || !within( frame.m_eye, from.m_eye, portal_step );
		}

		// in steps of 1/motion_rate s: how far the drawn eye and view moved, against the run's.
		void compare_steps( const frame_sample_t* frames, std::size_t count, motion_t& motion ) noexcept {
			double                up{ };
			double                across{ };
			double                turn{ };
			float                 next{ };
			const frame_sample_t* before{ };

			for( std::size_t index = 0; index < count; ++index ) {
				const frame_sample_t& frame = frames[ index ];

				// the frame that ends the step.
				if( before && frame.m_time < next )
					continue;

				next = frame.m_time + 1.0f / motion_rate;

				if( !before ) {
					before = &frame;
					continue;
				}

				const frame_sample_t& from = *before;
				before                     = &frame;

				if( step_breaks( from, frame ) )
					continue;

				// how far off was it?
				const float    run_across = length_of( frame.m_run.m_x - from.m_run.m_x,
				                                       frame.m_run.m_y - from.m_run.m_y );
				const float    eye_across = length_of( frame.m_eye.m_x - from.m_eye.m_x,
				                                       frame.m_eye.m_y - from.m_eye.m_y );
				const vector_t turned{ frame.m_view.m_x - from.m_view.m_x, frame.m_view.m_y - from.m_view.m_y, 0.0f };
				const vector_t run_turned{ frame.m_run_view.m_x - from.m_run_view.m_x,
				                           frame.m_run_view.m_y - from.m_run_view.m_y, 0.0f };

				const float up_off =
				    std::fabs( ( frame.m_eye.m_z - from.m_eye.m_z ) - ( frame.m_run.m_z - from.m_run.m_z ) );
				const float across_off = std::fabs( eye_across - run_across );
				const float turn_off   = view_apart( turned, run_turned );

				++motion.m_steps;
				up += static_cast< double >( up_off * up_off );
				across += static_cast< double >( across_off * across_off );
				turn += static_cast< double >( turn_off * turn_off );
				motion.m_up_most     = std::max( motion.m_up_most, up_off );
				motion.m_across_most = std::max( motion.m_across_most, across_off );
				motion.m_turn_most   = std::max( motion.m_turn_most, turn_off );
				motion.m_hitches += up_off > hitch_units || across_off > hitch_units ? 1u : 0u;
			}

			if( motion.m_steps == 0 )
				return;

			// the root mean squares.
			const double steps = static_cast< double >( motion.m_steps );
			motion.m_up        = static_cast< float >( std::sqrt( up / steps ) );
			motion.m_across    = static_cast< float >( std::sqrt( across / steps ) );
			motion.m_turn      = static_cast< float >( std::sqrt( turn / steps ) );
		}

		// the run's view turned faster than turning_speed from one frame to another.
		bool run_turned( const frame_sample_t& from, const frame_sample_t& to ) noexcept {
			const float time = to.m_time - from.m_time;

			return time > 0.0f && view_apart( to.m_run_view, from.m_run_view ) / time > turning_speed;
		}

		// the run's view turned faster than turning_speed over the step of
		// 1/motion_rate s before frames[ first ] and the one after
		// frames[ last ]: a still view between them was in a turn, not at
		// its end.
		bool run_turning( const frame_sample_t* frames, std::size_t count, std::size_t first,
		                  std::size_t last ) noexcept {
			// from one motion step before the stretch to one after it.
			std::size_t before = first;
			std::size_t after  = last;

			while( before > 0 && frames[ first ].m_time - frames[ before - 1 ].m_time <= 1.0f / motion_rate )
				--before;

			while( after + 1 < count && frames[ after + 1 ].m_time - frames[ last ].m_time <= 1.0f / motion_rate )
				++after;

			// did the run turn on both sides?
			return run_turned( frames[ before ], frames[ first ] ) && run_turned( frames[ last ], frames[ after ] );
		}

		// frame to frame: a still stretch between two turning frames, while
		// the run turned (the game's own view punch steps while it doesn't).
		void find_holds( const frame_sample_t* frames, std::size_t count, motion_t& motion ) noexcept {
			std::size_t still_from{ count };
			float       speed_before{ };

			for( std::size_t index = 1; index < count; ++index ) {
				const frame_sample_t& from  = frames[ index - 1 ];
				const frame_sample_t& frame = frames[ index ];
				const float           time  = frame.m_time - from.m_time;
				const bool            timed = time > 0.0f && time <= 2.0f / motion_rate;

				if( !timed || frame.m_portal || from.m_portal ) {
					still_from = count;
					continue;
				}

				const float turned = view_apart( frame.m_view, from.m_view );

				// it stands still from here on?
				if( turned < still_turn ) {
					if( still_from == count && speed_before > turning_speed )
						still_from = index - 1;

					continue;
				}

				// it turns again: was that in a turn of the run's?
				speed_before = turned / time;

				if( still_from < count && speed_before > turning_speed &&
				    run_turning( frames, count, still_from, index - 1 ) ) {
					++motion.m_holds;
					motion.m_held += from.m_time - frames[ still_from ].m_time;
				}

				still_from = count;
			}
		}
	}

	motion_t compare_motion( const frame_sample_t* frames, std::size_t count ) noexcept {
		motion_t motion{ };
		compare_steps( frames, count, motion );
		find_holds( frames, count, motion );

		return motion;
	}

	// -- its end --

	// once a drive, when its run ends or it stops (a run's flags come before
	// its demo's last command).
	void TestDrive::report( drive_t& drive ) {
		const Replay& replay   = drive.m_replay;
		comparison_t& compared = drive.m_compared;

		compared.m_reported = true;

		// its view, height and crouch.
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

		// its motion.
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

		if( m_sources.m_user_data && !drive.m_frames.empty( ) )
			write_frames( drive );
	}

	// the frame log: a row for each frame.
	void TestDrive::write_frames( drive_t& drive ) {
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

		// to the logs folder.
		const std::int32_t slot = drive.m_replay.slot( );
		char               path[ 64 ];
		std::snprintf( path, sizeof( path ), "/logs/test_drive_%d.csv", slot );

		const std::string file = std::string( m_sources.m_user_data ) + path;
		console_print( "[p2sr] test_drive: player %d's %zu frames %s %s\n", slot, drive.m_frames.size( ),
		               write_file( file, text ) ? "written to" : "couldn't be written to", file.c_str( ) );
		drive.m_frames.clear( );
	}
}

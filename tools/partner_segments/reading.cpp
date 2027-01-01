#include "picker.h"

#include "demo_files/demo_carried.h"
#include "demo_files/demo_positions.h"
#include "demo_files/demo_robot_track.h"
#include "demos/demo_commands.h"
#include "demos/demos.h"
#include "demos/stamp_format.h"
#include "fullgame/fullgame_categories.h"
#include "partner_sets/cache.h"
#include "text.h"

#include <cstdio>
#include <string_view>

// time the host's loads. the guest's commands can arrive several ticks later.
namespace p2sr::picker {
	bool transient_failure( const os::http_response_t& response ) noexcept {
		using os::http_status_t;
		if( response.m_status == http_status_t::http_error )
			return response.m_code == 429 || ( response.m_code >= 500 && response.m_code < 600 );

		return response.m_status == http_status_t::network_error || response.m_status == http_status_t::timeout ||
		       response.m_status == http_status_t::unavailable;
	}

	bool reaches_exit( const std::uint8_t* data, std::size_t size, std::int32_t exit_tick ) {
		return demos::last_server_tick( data, size ) >= exit_tick;
	}

	namespace {
		using sequence_t = std::vector< const run_demos::demo_t* >;

		// the final demo's timer includes the Calibration Course start and the ticks before each restart.
		bool timer( const run_demos::demo_t& last, std::vector< std::int32_t >& ticks ) {
			std::string bytes;
			if( last.m_map != fullgame::coop_course_5_end.m_map || !demos::read_demo( last.m_path, bytes ) )
				return false;

			const auto* data = reinterpret_cast< const std::uint8_t* >( bytes.data( ) );
			return demos::stamp::run_segments( data, bytes.size( ), ticks );
		}

		// ignore the joining video at tick zero. the first fullscreen reset after the fade starts the clock.
		struct timing_t {
			std::int32_t m_start{ };
			std::int32_t m_end{ };
		};

		timing_t timing( const std::vector< demos::console_command_t >& commands, bool last ) {
			CoopLevelTracker tracker;
			std::int32_t     start{ };

			for( const auto& command : commands ) {
				if( command.m_tick <= 0 )
					continue;

				const std::string_view line = command.m_text;
				const auto             name = line.substr( 0, line.find( ' ' ) );
				if( name == coop_transition_fadeout_command )
					tracker.fadeout( false, true );

				if( name == coop_primary_fullscreen_variable && ends_with( command.m_text, " 0" ) &&
				    tracker.fullscreen( 0, true ) )
					start = command.m_tick;

				const bool movie = name == coop_intro_video_command &&
				                   ends_with( line, fullgame::coop_course_5_end.m_target_name );
				const bool finished = last ? movie : name == coop_transition_video_command;
				if( finished && tracker.transition( true ) )
					return { start, command.m_tick };
			}

			return { start, 0 };
		}

		// the dropper itself can look like a button press during the load. only count play after the fade.
		bool played( const demos::robot_track_t& track, std::int32_t start ) {
			for( const auto& press : track.m_presses ) {
				if( press.m_down && press.m_tick >= start )
					return true;
			}

			for( const auto& portal : track.m_portals ) {
				if( portal.m_placed && portal.m_tick >= start )
					return true;
			}

			return !track.m_trips.empty( );
		}

		// both robots report deaths on the server clock. use the host's packets to locate the exit on it.
		struct window_t {
			std::int32_t m_start{ };
			std::int32_t m_end{ };
		};

		bool read_window( const std::uint8_t* data, std::size_t size, bool restart, load_t& load, window_t& window ) {
			std::vector< demos::console_command_t > commands;
			if( !demos::read_console_commands( data, size, commands ) )
				return false;

			// the timer knows when Calibration sent the robots to the droppers and when a restart happened.
			const auto& map   = load.m_pair.m_map;
			auto        clock = timing( commands, map == fullgame::coop_course_5_end.m_map );
			if( map == fullgame::coop_start.m_map ) {
				for( const auto& command : commands ) {
					if( command.m_tick > 0 && starts_with( command.m_text, coop_transition_video_command ) ) {
						clock.m_end = command.m_tick;
						break;
					}
				}

				clock.m_start = clock.m_end - load.m_pair.m_ticks;
			}

			if( clock.m_start <= 0 || ( restart && clock.m_end ) )
				return false;

			if( !restart )
				load.m_pair.m_ticks = clock.m_end - clock.m_start;

			if( load.m_pair.m_ticks <= 0 )
				return false;

			// the first packet at each boundary carries its server tick.
			std::vector< demos::server_tick_t > ticks;
			demos::read_server_ticks( data, size, ticks, true );
			for( const auto& tick : ticks ) {
				if( tick.m_tick < clock.m_start )
					continue;

				if( !window.m_start )
					window.m_start = tick.m_server;

				if( !restart && tick.m_tick >= clock.m_end ) {
					window.m_end = tick.m_server;
					break;
				}
			}

			return window.m_start > 0 && ( restart || window.m_end > window.m_start );
		}

		bool read_robot( const run_demos::demo_t& demo, bool restart, load_t& load, window_t& window ) {
			std::string bytes;
			if( !demos::read_demo( demo.m_path, bytes ) )
				return false;

			const auto* data = reinterpret_cast< const std::uint8_t* >( bytes.data( ) );
			const bool  blue = demo.m_robot == robot_t::blue;
			if( blue && !read_window( data, bytes.size( ), restart, load, window ) )
				return false;

			// a short guest recording could win by leaving out the last deaths.
			if( !blue && !restart && !reaches_exit( data, bytes.size( ), window.m_end ) )
				return false;

			// deaths after the transition belong to the game clearing the level.
			demos::robot_track_t track;
			if( !demos::read_robot_track( data, bytes.size( ), demo.m_robot, track ) )
				return false;

			auto& count = blue ? load.m_deaths.m_blue : load.m_deaths.m_orange;
			for( const auto tick : track.m_deaths ) {
				if( tick >= window.m_start && ( restart || tick <= window.m_end ) )
					++count;
			}

			if( !restart )
				return true;

			// any pickup, press, portal placement or trip means play had already started.
			std::vector< demos::carried_t > carried;
			if( !demos::read_carried( data, bytes.size( ), carried ) )
				return false;

			load.m_played = load.m_played || !carried.empty( ) || played( track, window.m_start );
			return true;
		}
	}

	bool read_run( const std::vector< run_demos::demo_t >& demos, candidate_t& run ) {
		// fetch sorted each robot's recordings in play order.
		sequence_t blue;
		sequence_t orange;
		for( const auto& demo : demos ) {
			if( demo.m_robot == robot_t::blue )
				blue.push_back( &demo );
			else if( demo.m_robot == robot_t::orange )
				orange.push_back( &demo );
		}

		if( blue.empty( ) || blue.size( ) != orange.size( ) )
			return false;

		// a missing split would shift every following level.
		std::vector< std::int32_t > ticks;
		if( !timer( *blue.back( ), ticks ) || ticks.size( ) != blue.size( ) )
			return false;

		const auto&           entry = run.m_download.m_run;
		std::vector< load_t > loads;
		std::int64_t          total{ };
		for( std::size_t index = 0; index < blue.size( ); ++index ) {
			auto& load    = loads.emplace_back( );
			auto& pair    = load.m_pair;
			pair.m_map    = blue[ index ]->m_map;
			pair.m_run_id = entry.m_id;
			pair.m_blue   = blue[ index ]->m_name;
			pair.m_orange = orange[ index ]->m_name;
			pair.m_ticks  = ticks[ index ];

			if( pair.m_ticks <= 0 || pair.m_map != orange[ index ]->m_map || !partner_sets::valid_segment( pair ) )
				return false;

			// only a completed level after Calibration has both timing commands.
			const bool restart = index + 1 < blue.size( ) && pair.m_map == blue[ index + 1 ]->m_map;
			window_t   window;
			if( !read_robot( *blue[ index ], restart, load, window ) ||
			    !read_robot( *orange[ index ], restart, load, window ) ) {
				std::fprintf( stderr, "Could not read %s and %s on %s.\n", pair.m_blue.c_str( ),
				              pair.m_orange.c_str( ), pair.m_map.c_str( ) );
				return false;
			}

			total += pair.m_ticks;
		}

		std::printf( "%s  %zu loads  %lld ticks  board %lld ms\n", entry.m_id.c_str( ), loads.size( ),
		             static_cast< long long >( total ), static_cast< long long >( entry.m_time_ms ) );
		return group_levels( loads, run );
	}
}

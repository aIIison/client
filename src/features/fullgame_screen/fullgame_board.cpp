#include "fullgame_board.h"

#include "display_format.h"
#include "run_demos/run_links.h"
#include "store.h"
#include "text.h"

#include <cstdint>
#include <cstdio>

namespace p2sr::fullgame {
	demo_links_t demo_links( const speedrun::run_t& run, char* note, std::size_t size ) {
		bool linked = false;
		for( const run_demos::link_t& link : run_demos::find_links( run.m_comment ) ) {
			switch( link.m_host ) {
			case run_demos::host_t::drive_file:
			case run_demos::host_t::drive_folder:
			case run_demos::host_t::dropbox:
			case run_demos::host_t::mediafire:
				copy_text( note, size, "" );
				return demo_links_t::downloadable;
			case run_demos::host_t::unknown:
				linked = true;
				break;
			case run_demos::host_t::video:
				break;
			}
		}

		copy_text( note, size, linked ? "Demos on a site the client can't fetch" : "No demos linked" );
		return linked ? demo_links_t::link_only : demo_links_t::none;
	}

	board_row_t board_row( const speedrun::run_t& run, std::int32_t index ) {
		board_row_t row{ };
		row.m_run = index;
		display::format_rank( run.m_place, row.m_rank, sizeof( row.m_rank ) );

		const std::size_t runners = run.m_runners.size( ) < 2 ? run.m_runners.size( ) : 2;
		for( std::size_t runner = 0; runner < runners; ++runner )
			copy_text( row.m_runners[ runner ], run.m_runners[ runner ].m_name );
		row.m_coop = runners == 2;
		if( row.m_coop )
			std::snprintf( row.m_name, sizeof( row.m_name ), "%s & %s", row.m_runners[ 0 ], row.m_runners[ 1 ] );
		else
			copy_text( row.m_name, runners == 1 ? row.m_runners[ 0 ] : "" );

		// speedrun.com's times are in milliseconds: a "tick" of 1 ms gives
		// the timer's own format.
		const std::int32_t ms = run.m_time_ms > 0 && run.m_time_ms < INT32_MAX ? static_cast< std::int32_t >( run.m_time_ms ) : no_time;
		display::format_time( ms, row.m_time, sizeof( row.m_time ), 0.001f );
		copy_text( row.m_date, run.m_date );

		row.m_demos     = static_cast< std::int32_t >( demo_links( run, row.m_demos_note, sizeof( row.m_demos_note ) ) );
		row.m_has_video = !run.m_videos.empty( );
		return row;
	}

	std::size_t build_board_rows( const std::vector< speedrun::run_t >& runs, board_row_t* rows, std::size_t capacity ) {
		std::size_t count = 0;
		for( ; count < runs.size( ) && count < capacity; ++count )
			rows[ count ] = board_row( runs[ count ], static_cast< std::int32_t >( count ) );
		return count;
	}

	std::vector< std::string > watch_paths( const std::vector< run_demos::demo_t >& demos ) {
		robot_t followed = robot_t::none;
		for( const run_demos::demo_t& demo : demos ) {
			if( demo.m_robot != robot_t::none ) {
				followed = demo.m_robot;
				break;
			}
		}

		std::vector< std::string > paths;
		for( const run_demos::demo_t& demo : demos ) {
			bool keep = followed == robot_t::none || demo.m_robot == robot_t::none || demo.m_robot == followed;
			if( !keep ) {
				// the other robot's demo stands in only where the followed
				// robot has none on that map.
				keep = true;
				for( const run_demos::demo_t& other : demos )
					keep = keep && !( other.m_robot == followed && other.m_map == demo.m_map );
			}
			if( keep )
				paths.push_back( demo.m_path );
		}
		return paths;
	}

	void format_board_head( std::size_t count, char* buffer, std::size_t size ) noexcept {
		if( count == 0 )
			copy_text( buffer, size, "No runs on this board yet" );
		else if( count == 1 )
			copy_text( buffer, size, "1 run from speedrun.com" );
		else
			std::snprintf( buffer, size, "%u runs from speedrun.com", static_cast< unsigned >( count ) );
	}
}

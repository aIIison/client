#include "fullgame_board.h"

#include "boards/demo_rules.h"
#include "demos/demos.h"
#include "demos/stamp_format.h"
#include "display_format.h"
#include "files.h"
#include "elements/row_window.h"
#include "fullgame/run_links.h"
#include "store.h"
#include "text.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <utility>

namespace p2sr::fullgame {
	namespace {
		// the first tick of the demo (bytes, of map) where an entity rule
		// fires; -1 for none, or one the demo can't show.
		std::int32_t fired_tick( const std::string& bytes, const char* map, const rule_t& rule,
		                         const std::string& game_root ) {
			const auto*                           data = reinterpret_cast< const std::uint8_t* >( bytes.data( ) );
			std::vector< demos::demo_position_t > positions;

			if( !demos::read_positions( data, bytes.size( ), positions ) || positions.empty( ) )
				return -1;

			const triggers::trigger_set_t           set = rule_set( rule );
			std::vector< boards::judgement_t >      judged;
			std::vector< triggers::replay_event_t > events;
			boards::demo_rule_events( data, bytes.size( ), positions, set, map, game_root.c_str( ), judged, events );

			if( judged.empty( ) || judged[ 0 ] != boards::judgement_t::judged )
				return -1;

			for( const triggers::replay_event_t& event : events ) {
				if( event.m_rule == &set.m_rules[ 0 ] )
					return event.m_tick;
			}

			return -1;
		}

		// each demo's time as the run's timer counted it, from the count its
		// last demo carries (one segment per demo), ending at board_ticks
		// when the board has the run (no_time: at the count's end). the
		// count holds the rules' time where the demo can't show it: a save
		// start's, the fixed cutscenes', coop's paused ticks left out. a
		// demo's uncounted ticks are taken at its start, its length
		// (lengths) as the playback plays it. false without one.
		bool timer_times( const std::vector< std::string >& paths, const std::vector< std::int32_t >& lengths,
		                  std::int32_t board_ticks, watch_bounds_t& bounds ) {
			std::string                 bytes;
			std::vector< std::int32_t > segments;

			if( paths.empty( ) || !read_file( paths.back( ), bytes ) ||
			    !demos::stamp::run_segments( reinterpret_cast< const std::uint8_t* >( bytes.data( ) ), bytes.size( ),
			                                 segments ) ||
			    segments.size( ) != paths.size( ) )
				return false;

			std::int32_t before{ };
			bounds.m_times.clear( );

			for( std::size_t demo = 0; demo < paths.size( ); ++demo ) {
				bounds.m_times.push_back( { before, lengths[ demo ] - segments[ demo ], segments[ demo ] } );
				before += segments[ demo ];
			}

			// the board's time is the verifiers' retime of the count, a tick or so off.
			demo_time_t& last = bounds.m_times.back( );
			if( board_ticks != no_time && board_ticks > last.m_before )
				last.m_ticks = board_ticks - last.m_before;

			bounds.m_start_ticks = 0;
			bounds.m_end_demo    = static_cast< std::int32_t >( paths.size( ) - 1 );
			bounds.m_end_tick    = last.m_ticks;

			return true;
		}
	}

	watch_bounds_t watch_bounds( const category_t& category, const std::vector< std::string >& paths,
	                             const std::string& game_root, std::int32_t board_ticks ) {
		watch_bounds_t              bounds{ };
		std::vector< std::int32_t > lengths;
		std::vector< std::string >  maps( paths.size( ) );

		for( std::size_t demo = 0; demo < paths.size( ); ++demo ) {
			lengths.push_back( demos::playback_ticks( paths[ demo ] ) );
			demos::demo_header_t header{ };
			if( demos::read_header( paths[ demo ], header ) )
				maps[ demo ] = header.m_map;
		}

		if( timer_times( paths, lengths, board_ticks, bounds ) ) {
			for( std::size_t demo = 0; demo < paths.size( ); ++demo )
				bounds.m_times[ demo ].m_map = maps[ demo ];

			return bounds;
		}

		// without the count each demo counts its length.
		std::int32_t before{ };

		for( std::size_t demo = 0; demo < paths.size( ); ++demo ) {
			bounds.m_times.push_back( { before, 0, lengths[ demo ], maps[ demo ] } );
			before += lengths[ demo ];
		}

		bounds.m_start_ticks = start_ticks( category, start_choices[ 0 ] );

		std::string bytes;
		std::size_t loaded = paths.size( );
		const auto  fired  = [ & ]( std::size_t demo, const rule_t& rule ) {
            if( rule.m_kind != rule_kind_t::entity || !equal_without_case( maps[ demo ], rule.m_map ) )
                return -1;

            if( loaded != demo && !read_file( paths[ demo ], bytes ) )
                return -1;
            loaded = demo;

            return fired_tick( bytes, maps[ demo ].c_str( ), rule, game_root );
		};

		std::int32_t end_demo = -1;
		std::int32_t end_tick{ };
		bool         every = true;

		for( std::size_t index = 0; index < category.m_end_count; ++index ) {
			const rule_t& rule = category.m_ends[ index ];
			std::int32_t  demo = -1;
			std::int32_t  tick{ };

			for( std::size_t at = 0; at < paths.size( ); ++at ) {
				if( !equal_without_case( maps[ at ], rule.m_map ) )
					continue;

				if( rule.m_kind == rule_kind_t::end ) {
					demo = static_cast< std::int32_t >( at );
					tick = lengths[ at ];
					continue;
				}

				if( const std::int32_t fires = fired( at, rule ); fires >= 0 ) {
					demo = static_cast< std::int32_t >( at );
					tick = fires;
					break;
				}
			}

			if( demo < 0 ) {
				every = false;
				continue;
			}

			const bool later = demo > end_demo || ( demo == end_demo && tick > end_tick );
			if( end_demo < 0 || later == category.m_every_end ) {
				end_demo = demo;
				end_tick = tick;
			}
		}

		if( end_demo >= 0 && ( every || !category.m_every_end ) ) {
			bounds.m_end_demo = end_demo;
			bounds.m_end_tick = end_tick;
		}

		return bounds;
	}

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
		const std::int32_t ms =
		    run.m_time_ms > 0 && run.m_time_ms < INT32_MAX ? static_cast< std::int32_t >( run.m_time_ms ) : no_time;
		display::format_time( ms, row.m_time, sizeof( row.m_time ), 0.001f );
		copy_text( row.m_date, run.m_date );

		row.m_demos = static_cast< std::int32_t >( demo_links( run, row.m_demos_note, sizeof( row.m_demos_note ) ) );
		row.m_has_video = !run.m_videos.empty( );

		return row;
	}

	std::size_t fill_board_window( const std::vector< speedrun::run_t >& runs, std::int32_t first, board_row_t* rows,
	                               std::size_t capacity ) {
		const auto        total = static_cast< std::int32_t >( runs.size( ) );
		const std::size_t count = runs.size( ) < capacity ? runs.size( ) : capacity;

		first = std::clamp( first, 0, total - static_cast< std::int32_t >( count ) );
		for( std::int32_t run = first; run < first + static_cast< std::int32_t >( count ); ++run ) {
			board_row_t& row = rows[ row_window_slot( run, static_cast< std::int32_t >( capacity ) ) ];
			if( row.m_run != run )
				row = board_row( runs[ static_cast< std::size_t >( run ) ], run );
		}

		return count;
	}

	std::int32_t next_page( const board_pages_t& pages, std::size_t held, std::int32_t window_end ) noexcept {
		if( pages.m_asking || pages.m_failed || pages.m_ended ||
		    window_end + board_page_margin < static_cast< std::int32_t >( held ) )
			return 0;

		return pages.m_top + speedrun::board_top;
	}

	std::size_t take_page( board_pages_t& pages, std::vector< speedrun::run_t >* runs,
	                       std::vector< speedrun::run_t >& held ) {
		pages.m_asking = false;
		pages.m_failed = !runs;

		if( !runs )
			return 0;

		pages.m_top += speedrun::board_top;
		const std::int32_t last   = held.empty( ) ? 0 : held.back( ).m_place;
		const std::size_t  before = held.size( );

		for( speedrun::run_t& run : *runs ) {
			if( run.m_place > last )
				held.push_back( std::move( run ) );
		}

		pages.m_ended = runs->size( ) < static_cast< std::size_t >( pages.m_top ) || held.size( ) == before;
		return held.size( ) - before;
	}

	std::int32_t retry_page( board_pages_t& pages ) noexcept {
		if( !pages.m_failed || pages.m_asking )
			return 0;

		pages.m_failed = false;
		return pages.m_top + speedrun::board_top;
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

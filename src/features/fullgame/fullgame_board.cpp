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

// the Board tab's rows and pages, and what Watch plays of a run and how its time runs through the demos.
namespace p2sr::fullgame {
	namespace {
		// one demo of a watched run, as its file says it.
		struct watched_demo_t {
			std::string  m_path;
			std::string  m_map;     // empty when unknown
			std::int32_t m_length;  // its ticks as the playback plays it
		};

		// a tick of a watched run: the demo (-1: none) and the tick in it.
		struct run_moment_t {
			std::int32_t m_demo{ -1 };
			std::int32_t m_tick{ };
		};

		// the first tick of the demo (bytes, of map) where an entity rule fires; -1 for none, or one the demo
		// can't show.
		std::int32_t fired_tick( const std::string& bytes, const char* map, const rule_t& rule,
		                         const std::string& game_root ) {
			// where the players were.
			const auto*                           data = reinterpret_cast< const std::uint8_t* >( bytes.data( ) );
			std::vector< demos::demo_position_t > positions;

			if( !demos::read_positions( data, bytes.size( ), positions ) || positions.empty( ) )
				return -1;

			// can the demo tell whether the rule fired?
			const triggers::trigger_set_t           set = rule_set( rule );
			std::vector< boards::judgement_t >      judged;
			std::vector< triggers::replay_event_t > events;
			boards::demo_rule_events( data, bytes.size( ), positions, set, map, game_root.c_str( ), judged, events );

			if( judged.empty( ) || judged[ 0 ] != boards::judgement_t::judged )
				return -1;

			// when it did first.
			for( const triggers::replay_event_t& event : events ) {
				if( event.m_rule == &set.m_rules[ 0 ] )
					return event.m_tick;
			}

			return -1;
		}

		// each demo's time as the run's timer counted it, from the count its last demo carries (one segment
		// per demo). the count holds the rules' time where the demo can't show it: a save start's, the fixed
		// cutscenes', coop's paused ticks left out. false without one.
		bool count_times( const std::vector< watched_demo_t >& demos, std::int32_t board_ticks,
		                  watch_bounds_t& bounds ) {
			std::string bytes;
			if( demos.empty( ) || !read_file( demos.back( ).m_path, bytes ) )
				return false;

			// the count, which has to be of these demos.
			const auto*                 data = reinterpret_cast< const std::uint8_t* >( bytes.data( ) );
			std::vector< std::int32_t > segments;

			if( !demos::stamp::run_segments( data, bytes.size( ), segments ) || segments.size( ) != demos.size( ) )
				return false;

			// a demo's uncounted ticks are taken at its start.
			std::int32_t before{ };

			for( std::size_t demo = 0; demo < demos.size( ); ++demo ) {
				demo_time_t time{ };
				time.m_before = before;
				time.m_skip   = demos[ demo ].m_length - segments[ demo ];
				time.m_ticks  = segments[ demo ];
				time.m_map    = demos[ demo ].m_map;
				bounds.m_times.push_back( time );

				before += segments[ demo ];
			}

			// the board's time is the verifiers' retime of the count, a tick or so off.
			demo_time_t& last = bounds.m_times.back( );
			if( board_ticks != no_time && board_ticks > last.m_before )
				last.m_ticks = board_ticks - last.m_before;

			// the run ends with its last demo.
			bounds.m_end_demo = static_cast< std::int32_t >( demos.size( ) - 1 );
			bounds.m_end_tick = last.m_ticks;

			return true;
		}

		// without the count each demo counts its length.
		void length_times( const std::vector< watched_demo_t >& demos, watch_bounds_t& bounds ) {
			std::int32_t before{ };

			for( const watched_demo_t& demo : demos ) {
				demo_time_t time{ };
				time.m_before = before;
				time.m_ticks  = demo.m_length;
				time.m_map    = demo.m_map;
				bounds.m_times.push_back( time );

				before += demo.m_length;
			}
		}

		// where a map end rule fires: at its map's last demo's end.
		run_moment_t map_end_moment( const std::vector< watched_demo_t >& demos, const rule_t& rule ) {
			run_moment_t moment{ };

			for( std::size_t demo = 0; demo < demos.size( ); ++demo ) {
				if( equal_without_case( demos[ demo ].m_map, rule.m_map ) )
					moment = { static_cast< std::int32_t >( demo ), demos[ demo ].m_length };
			}

			return moment;
		}

		// where an entity rule fires first in a demo of its map.
		run_moment_t entity_moment( const std::vector< watched_demo_t >& demos, const rule_t& rule,
		                            const std::string& game_root ) {
			// the first demo of the rule's map in which it fires.
			std::string bytes;

			for( std::size_t demo = 0; demo < demos.size( ); ++demo ) {
				const std::string& map = demos[ demo ].m_map;
				if( !equal_without_case( map, rule.m_map ) || !read_file( demos[ demo ].m_path, bytes ) )
					continue;

				// the tick it fires at.
				const std::int32_t tick = fired_tick( bytes, map.c_str( ), rule, game_root );
				if( tick >= 0 )
					return { static_cast< std::int32_t >( demo ), tick };
			}

			return { };
		}

		// where the live timer's end rules end the run: the last of them for a category that needs every one,
		// else the first. none when the demos don't show it.
		run_moment_t end_moment( const category_t& category, const std::vector< watched_demo_t >& demos,
		                         const std::string& game_root ) {
			run_moment_t end{ };

			for( std::size_t index = 0; index < category.m_end_count; ++index ) {
				const rule_t&      rule  = category.m_ends[ index ];
				const run_moment_t fired = rule.m_kind == rule_kind_t::end ? map_end_moment( demos, rule )
				                                                           : entity_moment( demos, rule, game_root );

				// a rule that never fired: the run can't end without it when every one counts.
				if( fired.m_demo < 0 ) {
					if( category.m_every_end )
						return { };

					continue;
				}

				// the last one when every one counts, else the first.
				const bool later = fired.m_demo > end.m_demo ||
				                   ( fired.m_demo == end.m_demo && fired.m_tick > end.m_tick );
				if( end.m_demo < 0 || later == category.m_every_end )
					end = fired;
			}

			return end;
		}
	}

	// -- watching a run --

	watch_bounds_t watch_bounds( const category_t& category, const std::vector< std::string >& paths,
	                             const std::string& game_root, std::int32_t board_ticks ) {
		// each demo's length and map.
		std::vector< watched_demo_t > demos;

		for( const std::string& path : paths ) {
			watched_demo_t demo{ };
			demo.m_path   = path;
			demo.m_length = demos::playback_ticks( path );

			demos::demo_header_t header{ };
			if( demos::read_header( path, header ) )
				demo.m_map = header.m_map;

			demos.push_back( demo );
		}

		// the run's own count is the best answer.
		watch_bounds_t bounds{ };
		if( count_times( demos, board_ticks, bounds ) )
			return bounds;

		// else a new game's start, or the category's fixed one, and the end as its rules fire.
		length_times( demos, bounds );
		bounds.m_start_ticks = start_ticks( category, start_choices[ 0 ] );

		const run_moment_t end = end_moment( category, demos, game_root );
		bounds.m_end_demo      = end.m_demo;
		bounds.m_end_tick      = end.m_tick;

		return bounds;
	}

	namespace {
		// the robot of the first demo that says one.
		robot_t first_robot( const std::vector< run_demos::demo_t >& demos ) {
			for( const run_demos::demo_t& demo : demos ) {
				if( demo.m_robot != robot_t::none )
					return demo.m_robot;
			}

			return robot_t::none;
		}

		// does the robot have a demo of this map?
		bool robot_played( const std::vector< run_demos::demo_t >& demos, robot_t robot, const std::string& map ) {
			for( const run_demos::demo_t& demo : demos ) {
				if( demo.m_robot == robot && demo.m_map == map )
					return true;
			}

			return false;
		}
	}

	std::vector< std::string > watch_paths( const std::vector< run_demos::demo_t >& demos ) {
		const robot_t              followed = first_robot( demos );
		std::vector< std::string > paths;

		for( const run_demos::demo_t& demo : demos ) {
			// the other robot's demo stands in only where the followed robot has none on that map.
			const bool other = demo.m_robot != robot_t::none && demo.m_robot != followed;
			if( other && robot_played( demos, followed, demo.m_map ) )
				continue;

			paths.push_back( demo.m_path );
		}

		return paths;
	}

	// -- the rows --

	demo_links_t demo_links( const speedrun::run_t& run, char* note, std::size_t size ) {
		// the first link the client can fetch is enough.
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
				// a site the client doesn't know may still have them.
				linked = true;
				break;
			case run_demos::host_t::video:
				break;
			}
		}

		// nothing to download: say why.
		if( linked ) {
			copy_text( note, size, "Demos on a site the client can't fetch" );
			return demo_links_t::link_only;
		}

		copy_text( note, size, "No demos linked" );

		return demo_links_t::none;
	}

	board_row_t board_row( const speedrun::run_t& run, std::int32_t index ) {
		board_row_t row{ };
		row.m_run = index;
		display::format_rank( run.m_place, row.m_rank, sizeof( row.m_rank ) );

		// who ran it: one name, or both of a coop run.
		const std::size_t runners = std::min< std::size_t >( run.m_runners.size( ), 2 );
		for( std::size_t runner = 0; runner < runners; ++runner )
			copy_text( row.m_runners[ runner ], run.m_runners[ runner ].m_name );

		row.m_coop = runners == 2;
		if( row.m_coop )
			std::snprintf( row.m_name, sizeof( row.m_name ), "%s & %s", row.m_runners[ 0 ], row.m_runners[ 1 ] );
		else
			copy_text( row.m_name, row.m_runners[ 0 ] );

		// speedrun.com's times are in milliseconds: a "tick" of 1 ms gives the timer's own format.
		const bool         timed        = run.m_time_ms > 0 && run.m_time_ms < INT32_MAX;
		const std::int32_t milliseconds = timed ? static_cast< std::int32_t >( run.m_time_ms ) : no_time;
		display::format_time( milliseconds, row.m_time, sizeof( row.m_time ), 0.001f );
		copy_text( row.m_date, run.m_date );

		// what there is to watch.
		const demo_links_t demos = demo_links( run, row.m_demos_note, sizeof( row.m_demos_note ) );
		row.m_demos              = static_cast< std::int32_t >( demos );
		row.m_has_video          = !run.m_videos.empty( );

		return row;
	}

	bool player_ran( const speedrun::run_t& run, const char* player ) noexcept {
		if( player[ 0 ] == '\0' )
			return false;

		for( const speedrun::runner_t& runner : run.m_runners ) {
			if( !runner.m_guest && equal_without_case( runner.m_name, player ) )
				return true;
		}

		return false;
	}

	std::size_t fill_board_window( const std::vector< speedrun::run_t >& runs, std::int32_t first, const char* player,
	                               board_row_t* rows, std::size_t capacity ) {
		const std::size_t  count = std::min( runs.size( ), capacity );
		const std::int32_t shown = static_cast< std::int32_t >( count );
		const std::int32_t last  = static_cast< std::int32_t >( runs.size( ) ) - shown;

		// the window stays inside the list, and only the rows that moved in are made.
		first = std::clamp( first, 0, last );

		for( std::int32_t run = first; run < first + shown; ++run ) {
			const speedrun::run_t& shown_run = runs[ static_cast< std::size_t >( run ) ];

			// a run keeps its slot while the window scrolls.
			board_row_t& row = rows[ row_window_slot( run, static_cast< std::int32_t >( capacity ) ) ];
			if( row.m_run != run )
				row = board_row( shown_run, run );

			// the name can change while the board is held.
			row.m_you = player_ran( shown_run, player );
		}

		return count;
	}

	void format_board_head( std::size_t count, char* buffer, std::size_t size ) noexcept {
		if( count == 0 )
			copy_text( buffer, size, "No runs on this board yet" );
		else if( count == 1 )
			copy_text( buffer, size, "1 run from speedrun.com" );
		else
			std::snprintf( buffer, size, "%u runs from speedrun.com", static_cast< unsigned >( count ) );
	}

	// -- the pages --

	std::int32_t next_page( const board_pages_t& pages, std::size_t held, std::int32_t window_end ) noexcept {
		if( pages.m_asking || pages.m_failed || pages.m_ended )
			return 0;

		// the window is still far from the end of the rows held.
		if( window_end + board_page_margin < static_cast< std::int32_t >( held ) )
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

		// the runs past the last place held are new.
		const std::int32_t last   = held.empty( ) ? 0 : held.back( ).m_place;
		const std::size_t  before = held.size( );

		for( speedrun::run_t& run : *runs ) {
			if( run.m_place > last )
				held.push_back( std::move( run ) );
		}

		// a page shorter than its top, or without anything new, is the last one.
		const std::size_t added = held.size( ) - before;
		pages.m_ended           = added == 0 || runs->size( ) < static_cast< std::size_t >( pages.m_top );

		return added;
	}

	std::int32_t retry_page( board_pages_t& pages ) noexcept {
		if( !pages.m_failed || pages.m_asking )
			return 0;

		pages.m_failed = false;

		return pages.m_top + speedrun::board_top;
	}
}

#include "board_runs.h"

#include "boards.h"
#include "checkpoints.h"
#include "cm_maps.h"
#include "demo_rules.h"
#include "demo_files/demo_runner.h"
#include "files.h"
#include "text.h"
#include "triggers/triggers.h"

#include <cstdio>
#include <cstring>
#include <new>
#include <system_error>
#include <utility>

namespace p2sr::boards {
	void format_run_status( run_status_t status, std::size_t split_count, bool from_board, char* buffer,
	                        std::size_t size ) noexcept {
		if( !buffer || size == 0 )
			return;

		switch( status ) {
		case run_status_t::ready:
			if( from_board )
				std::snprintf( buffer, size, split_count == 1 ? "%u split from the board" : "%u splits from the board",
				               static_cast< unsigned >( split_count ) );
			else
				std::snprintf( buffer, size,
				               split_count == 1 ? "%u split from the run's demo" : "%u splits from the run's demo",
				               static_cast< unsigned >( split_count ) );

			return;
		case run_status_t::fetching:
		case run_status_t::matching:
		case run_status_t::unmatched:
			copy_text( buffer, size, "Loading the run's splits from the board" );

			return;
		case run_status_t::downloading:
			copy_text( buffer, size, "Downloading the run's demo" );

			return;
		case run_status_t::reading:
			copy_text( buffer, size, "Working out the run's splits from its demo" );

			return;
		case run_status_t::path_only:
			copy_text( buffer, size, "No splits recorded for this run: the timer shows your pace against its route" );

			return;
		case run_status_t::no_demo:
			copy_text( buffer, size, "Final time only: the board has no demo of this run" );

			return;
		case run_status_t::offline:
			copy_text( buffer, size, "Final time only: the demo couldn't be downloaded, the boards are offline" );

			return;
		case run_status_t::download_failed:
			copy_text( buffer, size, "Final time only: the board didn't send the run's demo" );

			return;
		case run_status_t::unreadable:
			copy_text( buffer, size, "Final time only: the run's demo couldn't be read" );

			return;
		case run_status_t::no_triggers:
			copy_text( buffer, size, "Final time only: this chamber has no split triggers" );

			return;
		case run_status_t::not_replayable:
			copy_text( buffer, size, "Final time only: this chamber's split triggers can't be replayed from a demo" );

			return;
		default:
			copy_text( buffer, size, "Loading the run's splits" );

			return;
		}
	}

	// ---- the boards' segments -------------------------------------------------

	namespace {
		// the rule a segment names: its name after "<set name> - ", else
		// after the first " - " (another category's name), else all of it.
		const char* segment_rule( const char* segment, const std::string& set_name ) noexcept {
			const std::size_t length = set_name.size( );
			if( length > 0 && std::strncmp( segment, set_name.c_str( ), length ) == 0 &&
			    std::strncmp( segment + length, " - ", 3 ) == 0 )
				return segment + length + 3;

			const char* separator = std::strstr( segment, " - " );
			return separator ? separator + 3 : segment;
		}

		bool split_rule( const triggers::trigger_set_t& set, const triggers::rule_t& rule ) noexcept {
			return ( rule.m_action == triggers::action_t::inherit ? set.m_default_action : rule.m_action ) ==
			       triggers::action_t::split;
		}

		// an older category's name for one player's split: "Ground B"
		// and "Ground O", or "Start Catapult - Blue", are "<checkpoint>
		// Blue" or "<checkpoint> Orange" in today's sets. empty for any
		// other name. "Flags 1" and "Flags 2" name the first and the second
		// player to flag, not a colour, so they stay unmatched.
		std::string player_alias( const char* name ) {
			constexpr const char* endings[][ 2 ]{
			    { " B", " Blue" }, { " O", " Orange" }, { " - Blue", " Blue" }, { " - Orange", " Orange" } };
			const std::size_t length = std::strlen( name );

			for( const auto& ending : endings ) {
				const std::size_t size = std::strlen( ending[ 0 ] );
				if( length > size && std::strcmp( name + length - size, ending[ 0 ] ) == 0 )
					return std::string{ name, length - size } + ending[ 1 ];
			}

			return { };
		}

		// a set with a rule for one player of a coop pair: the order the two
		// reach their halves differs from run to run, so its segments are
		// never matched in order.
		bool has_player_rules( const triggers::trigger_set_t& set ) noexcept {
			for( const triggers::rule_t& rule : set.m_rules ) {
				player_split_t player{ };
				if( player_split( rule.m_name.c_str( ), player ) )
					return true;
			}

			return false;
		}
	}

	std::size_t match_segments( const triggers::trigger_set_t& set, const leaderboard::segment_t* segments,
	                            std::size_t count, split_t* splits, std::size_t capacity ) {
		if( !segments || !splits || capacity == 0 )
			return 0;

		std::size_t rules{ };

		for( const triggers::rule_t& rule : set.m_rules )
			rules += split_rule( set, rule ) ? 1 : 0;

		// by name: each split rule once, at the time its segment ended; an
		// older category's name for one player's split by its colour.
		std::size_t  matched{ };
		std::int64_t ticks{ };
		const auto   match = [ & ]( const char* name ) {
            for( const triggers::rule_t& rule : set.m_rules ) {
                if( !split_rule( set, rule ) || rule.m_name != name || timer::find_split( splits, matched, name ) )
                    continue;

                copy_text( splits[ matched ].m_name, sizeof( splits[ matched ].m_name ), name );
                splits[ matched++ ].m_ticks = static_cast< std::int32_t >( ticks );

                return true;
            }

            return false;
		};

		for( std::size_t index = 0; index < count && matched < capacity; ++index ) {
			ticks += segments[ index ].m_ticks;
			const char* name = segment_rule( segments[ index ].m_name, set.m_name );
			if( !match( name ) ) {
				const std::string alias = player_alias( name );
				if( !alias.empty( ) )
					match( alias.c_str( ) );
			}
		}

		// renamed rules: one segment per split rule, then the finish. a
		// guess, so only for a set the run's demo can't replay: the player's
		// own zones have other names than the boards' category and its rules,
		// and the demo gives their exact times. never for a coop set
		// with one player's rules, whose order changes between runs.
		if( matched > 0 || rules == 0 || count != rules + 1 || triggers::replayable( set ) || has_player_rules( set ) )
			return matched;

		ticks = 0;

		for( const triggers::rule_t& rule : set.m_rules ) {
			if( !split_rule( set, rule ) || matched >= capacity )
				continue;

			ticks += segments[ matched ].m_ticks;
			copy_text( splits[ matched ].m_name, sizeof( splits[ matched ].m_name ), rule.m_name );
			splits[ matched++ ].m_ticks = static_cast< std::int32_t >( ticks );
		}

		return matched;
	}

	bool has_split_rules( const triggers::trigger_set_t& set ) noexcept {
		for( const triggers::rule_t& rule : set.m_rules ) {
			if( split_rule( set, rule ) )
				return true;
		}

		return false;
	}

	run_status_t board_splits( const char* user_data, const char* map, const leaderboard::segment_t* segments,
	                           std::size_t count, split_t* splits, std::size_t capacity, std::size_t& split_count ) {
		split_count = 0;

		if( !user_data || !map || !splits )
			return run_status_t::unmatched;

		triggers::trigger_set_t set;
		std::string             error;

		if( !triggers::load_for_map( user_data, map, set, error ) )
			return run_status_t::no_triggers;

		split_count = match_segments( set, segments, count, splits, capacity );
		return split_count > 0 ? run_status_t::ready : run_status_t::unmatched;
	}

	// ---- the cache ------------------------------------------------------------

	const cached_run_t* RunCache::find( const run_key_t& key ) const noexcept {
		for( const cached_run_t& run : m_runs ) {
			if( run.m_used != 0 && same_run( run.m_key, key ) )
				return &run;
		}

		return nullptr;
	}

	cached_run_t& RunCache::take( const run_key_t& key ) noexcept {
		cached_run_t* oldest = &m_runs[ 0 ];

		for( cached_run_t& run : m_runs ) {
			if( run.m_used != 0 && same_run( run.m_key, key ) ) {
				run.m_used = ++m_clock;
				return run;
			}

			if( run.m_used < oldest->m_used )
				oldest = &run;
		}

		oldest->m_key        = key;
		oldest->m_status     = run_status_t::unknown;
		oldest->m_count      = 0;
		oldest->m_from_board = false;
		oldest->m_path.clear( );
		oldest->m_used = ++m_clock;

		return *oldest;
	}

	void RunCache::forget( const run_key_t& key ) noexcept {
		for( cached_run_t& run : m_runs ) {
			if( run.m_used != 0 && same_run( run.m_key, key ) )
				run.m_used = 0;
		}
	}

	void RunCache::clear( ) noexcept {
		for( cached_run_t& run : m_runs )
			run.m_used = 0;
	}

	// ---- reading a demo -------------------------------------------------------

	void demo_path( const demos::demo_position_t* positions, std::size_t count,
	                std::vector< timer::path_point_t >& path ) {
		path.clear( );

		if( !positions || count == 0 )
			return;

		// a run longer than the path holds keeps every few positions.
		const std::size_t step = ( count + timer::max_path_points - 1 ) / timer::max_path_points;
		path.reserve( count / step + 1 );

		for( std::size_t index = 0; index < count; index += step ) {
			timer::path_point_t point{ };
			point.m_ticks    = positions[ index ].m_tick - positions[ 0 ].m_tick;
			point.m_position = positions[ index ].m_origin;
			path.push_back( point );
		}
	}

	run_status_t replay_demo( const char* path, const char* user_data, const char* map, std::int32_t final_ticks,
	                          split_t* splits, std::size_t capacity, std::size_t& count,
	                          std::vector< timer::path_point_t >& run_path, std::int32_t* run_start,
	                          const char* game_root, std::string* unjudged ) {
		count = 0;
		run_path.clear( );

		if( unjudged )
			unjudged->clear( );

		if( !path || !user_data || !map || !splits )
			return run_status_t::unreadable;

		std::string bytes;

		if( !read_file( path, bytes ) )
			return run_status_t::unreadable;

		const auto*                           data    = reinterpret_cast< const std::uint8_t* >( bytes.data( ) );
		const cm_map_t*                       chamber = find_cm_map( map );
		std::vector< demos::demo_position_t > positions;

		if( !demos::read_run_positions( data, bytes.size( ), chamber != nullptr, final_ticks, positions ) ||
		    positions.empty( ) )
			return run_status_t::unreadable;

		if( run_start )
			*run_start = positions.front( ).m_tick;

		// without split triggers (or with ones the demo can't judge), the
		// pace against the run's path is what is left.
		triggers::trigger_set_t set;
		std::string             error;

		const bool loaded = triggers::load_for_map( user_data, map, set, error );
		if( loaded ) {
			std::vector< triggers::replay_point_t > points( positions.size( ) );

			for( std::size_t index = 0; index < positions.size( ); ++index ) {
				points[ index ].m_tick     = positions[ index ].m_tick;
				points[ index ].m_position = positions[ index ].m_origin;
			}

			std::vector< triggers::replay_event_t > events;
			std::vector< judgement_t >              judged;
			demo_rule_events( data, bytes.size( ), positions, set, map, game_root, judged, events );

			const bool enough = judged_enough( set, judged );
			if( enough )
				count = triggers::replay_splits( set, timer::cm_category, points.data( ), points.size( ),
				                                 events.data( ), events.size( ), splits, capacity );

			if( unjudged )
				*unjudged = unjudged_names(
				    set, enough ? judged : std::vector< judgement_t >( set.m_rules.size( ), judgement_t::unjudged ) );

			if( count > 0 )
				return run_status_t::ready;
		}

		demo_path( positions.data( ), positions.size( ), run_path );

		if( !run_path.empty( ) )
			return run_status_t::path_only;

		return loaded ? run_status_t::not_replayable : run_status_t::no_triggers;
	}

	// ---- the worker -----------------------------------------------------------

	RunReader::~RunReader( ) {
		stop( );
	}

	bool RunReader::start( const char* user_data ) {
		stop( );

		if( !user_data || !user_data[ 0 ] )
			return false;

		m_user_data = user_data;
		return true;
	}

	void RunReader::stop( ) {
		{
			const std::lock_guard lock{ m_mutex };
			m_stop = true;
		}

		m_wake.notify_all( );

		if( m_worker.joinable( ) )
			m_worker.join( );

		for( job_t& job : m_jobs ) {
			job.m_state = slot_t::free;
			job.m_path.clear( );
			job.m_segments.clear( );
			job.m_run_path.clear( );
		}

		m_pending = 0;
		m_user_data.clear( );
	}

	bool RunReader::read( const run_key_t& key, std::string& path, std::int32_t final_ticks ) {
		std::vector< leaderboard::segment_t > none;
		return !path.empty( ) && queue( key, path, none, final_ticks );
	}

	bool RunReader::match( const run_key_t& key, std::vector< leaderboard::segment_t >& segments ) {
		std::string none;
		return !segments.empty( ) && queue( key, none, segments, no_time );
	}

	bool RunReader::queue( const run_key_t& key, std::string& path, std::vector< leaderboard::segment_t >& segments,
	                       std::int32_t final_ticks ) {
		if( m_user_data.empty( ) )
			return false;

		// the thread starts with the first job, so a client that never
		// compares against a board run has none.
		if( !m_worker.joinable( ) ) {
			m_stop = false;
			try {
				m_worker = std::thread( [ this ] { work( ); } );
			} catch( const std::system_error& ) {
				return false;
			}
		}

		{
			const std::lock_guard lock{ m_mutex };
			job_t*                free = nullptr;

			for( job_t& job : m_jobs ) {
				if( job.m_state == slot_t::free ) {
					free = &job;
					break;
				}
			}

			if( !free )
				return false;

			free->m_key = key;
			free->m_path.swap( path );
			free->m_segments.swap( segments );
			free->m_final_ticks = final_ticks;
			free->m_state       = slot_t::queued;
			free->m_order       = ++m_order;
		}

		++m_pending;
		m_wake.notify_one( );

		return true;
	}

	bool RunReader::take( RunCache& cache, run_key_t& key ) {
		if( m_pending == 0 )
			return false;

		std::unique_lock lock{ m_mutex, std::try_to_lock };
		if( !lock.owns_lock( ) )
			return false;

		job_t* done = nullptr;

		for( job_t& job : m_jobs ) {
			if( job.m_state == slot_t::done && ( !done || job.m_order < done->m_order ) )
				done = &job;
		}

		if( !done )
			return false;

		cached_run_t& run = cache.take( done->m_key );
		run.m_status      = done->m_status;
		run.m_count       = done->m_count;
		run.m_from_board  = done->m_path.empty( );

		for( std::size_t index = 0; index < done->m_count; ++index )
			run.m_splits[ index ] = done->m_splits[ index ];

		// the path moves into the cache; the job keeps the cache's old one.
		run.m_path.swap( done->m_run_path );
		key           = done->m_key;
		done->m_state = slot_t::free;
		done->m_path.clear( );
		done->m_segments.clear( );
		done->m_run_path.clear( );
		--m_pending;

		return true;
	}

	// one job at a time, oldest first; the queue's lock is never held
	// while a file is read.
	void RunReader::work( ) {
		for( ;; ) {
			job_t* job = nullptr;
			{
				std::unique_lock lock{ m_mutex };
				m_wake.wait( lock, [ this ] {
					if( m_stop )
						return true;

					for( const job_t& queued : m_jobs ) {
						if( queued.m_state == slot_t::queued )
							return true;
					}

					return false;
				} );

				if( m_stop )
					return;

				for( job_t& queued : m_jobs ) {
					if( queued.m_state == slot_t::queued && ( !job || queued.m_order < job->m_order ) )
						job = &queued;
				}

				job->m_state = slot_t::working;
			}

			const std::int32_t map = job->m_key.m_map;
			std::size_t        count{ };
			run_status_t       status = job->m_path.empty( ) ? run_status_t::unmatched : run_status_t::unreadable;

			// a demo too big to hold is one that can't be read.
			try {
				if( map >= 0 && static_cast< std::size_t >( map ) < cm_map_count ) {
					const char* file = cm_maps[ map ].m_file;

					if( job->m_path.empty( ) )
						status = board_splits( m_user_data.c_str( ), file, job->m_segments.data( ),
						                       job->m_segments.size( ), job->m_splits.data( ), job->m_splits.size( ),
						                       count );
					else
						status = replay_demo( job->m_path.c_str( ), m_user_data.c_str( ), file, job->m_final_ticks,
						                      job->m_splits.data( ), job->m_splits.size( ), count, job->m_run_path );
				}
			} catch( const std::bad_alloc& ) {
				status = job->m_path.empty( ) ? run_status_t::unmatched : run_status_t::unreadable;
				count  = 0;
				job->m_run_path.clear( );
			}

			const std::lock_guard lock{ m_mutex };
			job->m_status = status;
			job->m_count  = count;
			job->m_state  = slot_t::done;
		}
	}
}

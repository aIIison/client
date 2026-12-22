#include "board_runs.h"

#include "boards.h"
#include "checkpoints.h"
#include "cm_maps.h"
#include "demo_rules.h"
#include "demo_files/demo_runner.h"
#include "files.h"
#include "text.h"
#include "ticks.h"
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
		const bool              loaded = triggers::load_for_map( user_data, map, set, error );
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

	// ---- the boards' board runs ------------------------------------------------

	namespace {
		// a board entry's run: the demo Watch would play of it, or none, and
		// that runner's changelog id.
		run_key_t entry_key( std::size_t index, const leaderboard::board_entry_t& entry,
		                     leaderboard::source_t source ) noexcept {
			const leaderboard::runner_t* runner = demo_runner( entry );
			return { static_cast< std::int32_t >( index ), runner ? runner->m_demo_id : 0, source,
			         runner ? runner->m_changelog_id : 0 };
		}

		// runs without a demo share their key, so their row tells them apart.
		bool same_row( const run_key_t& key, const board_row_t& row, const run_key_t& other,
		               const board_row_t& other_row ) noexcept {
			return same_run( key, other ) &&
			       ( key.m_demo != 0 || ( std::strcmp( row.m_name, other_row.m_name ) == 0 &&
			                              std::strcmp( row.m_time, other_row.m_time ) == 0 ) );
		}
	}

	bool Boards::compared_run( std::size_t index, timer::comparison_t comparison, run_key_t& key, board_row_t& row,
	                           std::int32_t& ticks, bool& world_record ) {
		const map_board_t&  board  = m_boards[ index ];
		const chosen_run_t& chosen = m_chosen[ index ];
		if( comparison == timer::comparison_t::board_run && chosen.m_set ) {
			key          = chosen.m_key;
			row          = chosen.m_row;
			ticks        = chosen.m_ticks;
			world_record = false;
			return true;
		}

		// "Board run" with no run picked on this chamber (the pick isn't
		// kept between starts) measures against the WR, and says so.
		if( comparison != timer::comparison_t::world_record && comparison != timer::comparison_t::board_run )
			return false;
		if( !board.m_known || board.m_entries.empty( ) )
			return false;

		const leaderboard::board_entry_t& first = board.m_entries.front( );
		key                                     = entry_key( index, first, board.m_source );
		row                                     = entry_row( first, 0 );
		ticks                                   = ticks_from_centiseconds( first.m_score, default_interval_per_tick );
		world_record                            = true;
		return true;
	}

	// the player's own entry on a known board: found by their Steam ID.
	bool Boards::own_run( std::size_t index, run_key_t& key, board_row_t& row, std::int32_t& ticks ) const {
		const map_board_t& board = m_boards[ index ];
		const std::int32_t you =
		    board.m_known ? find_entry( board.m_entries.data( ), board.m_entries.size( ), m_profile ) : -1;
		if( you < 0 )
			return false;

		const leaderboard::board_entry_t& entry = board.m_entries[ static_cast< std::size_t >( you ) ];
		key                                     = entry_key( index, entry, board.m_source );
		row                                     = entry_row( entry, you );
		ticks                                   = ticks_from_centiseconds( entry.m_score, default_interval_per_tick );
		return true;
	}

	// a run's splits as far as they got; the first ask starts on them.
	const cached_run_t* Boards::known_run( const run_key_t& key, run_fetch_t& fetch ) {
		if( !m_runs.find( key ) )
			fetch_run( key, fetch );

		return m_runs.find( key );
	}

	// the boards' segments first (new boards only), then the demo.
	void Boards::fetch_run( const run_key_t& key, run_fetch_t& fetch ) {
		cached_run_t& run = m_runs.take( key );
		if( run.m_status != run_status_t::unknown )
			return;

		++m_revision;
		++m_runs_revision;
		if( key.m_changelog > 0 && key.m_source == leaderboard::source_t::new_boards && m_sources.m_leaderboard &&
		    m_sources.m_user_data ) {
			request_run( key, true, fetch );
			return;
		}

		request_run( key, false, fetch );
	}

	// one fetch per slot at a time: a newer pick replaces one still out.
	void Boards::request_run( const run_key_t& key, bool segments, run_fetch_t& fetch ) {
		Leaderboard* source = m_sources.m_leaderboard;
		if( !segments && key.m_demo == 0 ) {
			m_runs.take( key ).m_status = run_status_t::no_demo;
			return;
		}
		if( !source || !m_sources.m_user_data ) {
			m_runs.take( key ).m_status = run_status_t::download_failed;
			return;
		}

		if( fetch.m_request != invalid_board_request ) {
			source->cancel( fetch.m_request );
			if( !same_run( fetch.m_key, key ) )
				m_runs.forget( fetch.m_key );
		}
		// taken again: forgetting the replaced run may have freed this entry.
		fetch.m_request      = segments ? source->request_segments( key.m_changelog )
		                                : source->request_demo( key.m_demo, key.m_source );
		fetch.m_key          = key;
		run_status_t& status = m_runs.take( key ).m_status;
		if( fetch.m_request != invalid_board_request )
			status = segments ? run_status_t::fetching : run_status_t::downloading;
		else if( segments )
			request_run( key, false, fetch );
		else
			status = run_status_t::download_failed;
	}

	void Boards::finish_run_segments( board_result_t& result, run_fetch_t& fetch ) {
		fetch.m_request = invalid_board_request;
		if( result.m_status == board_status_t::cancelled )
			return;

		++m_revision;
		++m_runs_revision;
		// the boards' segments go to the worker; without any (or offline), the demo.
		cached_run_t& run = m_runs.take( fetch.m_key );
		if( ( result.m_status == board_status_t::ok || result.m_status == board_status_t::stale ) &&
		    m_reader.match( fetch.m_key, result.m_segments ) )
			run.m_status = run_status_t::matching;
		else
			request_run( fetch.m_key, false, fetch );
	}

	void Boards::finish_run_download( board_result_t& result, run_fetch_t& fetch ) {
		fetch.m_request = invalid_board_request;
		if( result.m_status == board_status_t::cancelled )
			return;

		++m_revision;
		++m_runs_revision;
		cached_run_t& run = m_runs.take( fetch.m_key );
		if( result.m_status != board_status_t::ok || result.m_demo_path.empty( ) )
			run.m_status = result.m_status == board_status_t::offline ? run_status_t::offline
			                                                          : run_status_t::download_failed;
		else
			run.m_status = m_reader.read( fetch.m_key, result.m_demo_path, run_ticks( fetch.m_key ) )
			                   ? run_status_t::reading
			                   : run_status_t::unreadable;
	}

	// a job the worker finished: segments that named none of the split
	// rules send the run on to its demo, in the slot that fetched it.
	void Boards::finish_run_job( const run_key_t& key ) {
		++m_revision;
		++m_runs_revision;
		const cached_run_t* run = m_runs.find( key );
		if( run && run->m_status == run_status_t::unmatched )
			request_run( key, false,
			             same_run( key, m_own_fetch.m_key )    ? m_own_fetch
			             : same_run( key, m_view_fetch.m_key ) ? m_view_fetch
			                                                   : m_compare_fetch );
	}

	// every run fetch and the own run's demo stop; a run still out is
	// asked for again when wanted.
	void Boards::cancel_runs( ) {
		Leaderboard* source = m_sources.m_leaderboard;
		for( run_fetch_t* fetch : { &m_compare_fetch, &m_own_fetch, &m_view_fetch } ) {
			if( fetch->m_request == invalid_board_request )
				continue;

			if( source )
				source->cancel( fetch->m_request );
			m_runs.forget( fetch->m_key );
			fetch->m_request = invalid_board_request;
		}
		cancel_slot( m_ghost_demo );
		cancel_slot( m_role_demo );
		for( demo_slot_t& slot : m_partner_demo )
			cancel_slot( slot );
	}

	void Boards::cancel_slot( demo_slot_t& slot ) {
		if( slot.m_request != invalid_board_request && m_sources.m_leaderboard )
			m_sources.m_leaderboard->cancel( slot.m_request );
		slot.m_request = invalid_board_request;
	}

	leaderboard::board_entry_t* Boards::demo_entry( std::size_t index, std::int64_t demo ) {
		for( leaderboard::board_entry_t& entry : m_boards[ index ].m_entries ) {
			if( demo > 0 && ( entry.m_runners[ 0 ].m_demo_id == demo || entry.m_runners[ 1 ].m_demo_id == demo ) )
				return &entry;
		}

		return nullptr;
	}

	std::int32_t Boards::run_ticks( const run_key_t& key ) {
		const leaderboard::board_entry_t* entry =
		    key.m_map >= 0 ? demo_entry( static_cast< std::size_t >( key.m_map ), key.m_demo ) : nullptr;
		return entry ? ticks_from_centiseconds( entry->m_score, default_interval_per_tick ) : no_time;
	}

	void Boards::learn_robots( std::int32_t map, std::int64_t demo, const std::string& path ) {
		leaderboard::board_entry_t* entry = map >= 0 ? demo_entry( static_cast< std::size_t >( map ), demo ) : nullptr;
		if( !entry || entry->m_runner_count < 2 || entry->m_roles )
			return;

		const robot_t robot = demos::recorded_robot_file( path );
		if( robot == robot_t::none )
			return;

		if( ( robot == robot_t::blue ) != ( entry->m_runners[ 0 ].m_demo_id == demo ) )
			std::swap( entry->m_runners[ 0 ], entry->m_runners[ 1 ] );
		entry->m_roles = true;
		++m_revision;
	}

	run_status_t Boards::run_demo( const char* map, timer::comparison_t comparison, robot_t robot, char* path,
	                               std::size_t size ) {
		return slot_demo( m_ghost_demo, map, comparison, robot, path, size, nullptr );
	}

	run_status_t Boards::partner_demo( const char* map, timer::comparison_t comparison, robot_t robot, char* path,
	                                   std::size_t size, std::int32_t* ticks ) {
		// nothing else may have asked for this map's board yet (the
		// Practice screen doesn't); asking again within its age is free.
		if( map_board_t* board = m_enabled ? find_board( map ) : nullptr )
			ask( static_cast< std::size_t >( board - m_boards.data( ) ), false );
		return slot_demo( m_partner_demo[ robot == robot_t::blue ? 0 : 1 ], map, comparison, robot, path, size, ticks );
	}

	run_status_t Boards::demo_robot( const char* map, std::int64_t demo, robot_t& robot ) {
		robot              = robot_t::none;
		map_board_t* board = m_enabled ? find_board( map ) : nullptr;
		if( !board || !board->m_known || demo <= 0 )
			return run_status_t::unknown;

		const std::size_t                 index = static_cast< std::size_t >( board - m_boards.data( ) );
		const leaderboard::board_entry_t* entry = demo_entry( index, demo );
		if( !entry || entry->m_runner_count < 2 )
			return run_status_t::unknown;
		if( entry->m_roles ) {
			robot = entry->m_runners[ 0 ].m_demo_id == demo ? robot_t::blue : robot_t::orange;
			return run_status_t::ready;
		}

		// an older run doesn't say who was which: its demo does, once read
		// (learn_robots). a download that ended without roles failed.
		const run_key_t key{ static_cast< std::int32_t >( index ), demo, board->m_source, 0 };
		if( !same_run( key, m_role_demo.m_key ) ) {
			cancel_slot( m_role_demo );
			m_role_demo       = { };
			m_role_demo.m_key = key;
		}
		if( !m_role_demo.m_path.empty( ) )
			return run_status_t::unreadable;
		if( m_role_demo.m_failure != run_status_t::ready )
			return m_role_demo.m_failure;
		if( m_role_demo.m_request == invalid_board_request ) {
			m_role_demo.m_request = m_sources.m_leaderboard
			                            ? m_sources.m_leaderboard->request_demo( demo, board->m_source )
			                            : invalid_board_request;
			if( m_role_demo.m_request == invalid_board_request ) {
				m_role_demo.m_failure = run_status_t::download_failed;
				return m_role_demo.m_failure;
			}
		}

		return run_status_t::downloading;
	}

	bool Boards::compare_demo( const char* map, std::int64_t demo ) {
		map_board_t* board = m_enabled ? find_board( map ) : nullptr;
		if( !board || !board->m_known || demo <= 0 )
			return false;

		const leaderboard::board_entry_t* entry = demo_entry( static_cast< std::size_t >( board - m_boards.data( ) ),
		                                                      demo );
		return entry && compare( map, static_cast< std::int32_t >( entry - board->m_entries.data( ) ) );
	}

	void Boards::retry_partner_demo( ) {
		bool failed{ };
		for( demo_slot_t& slot : m_partner_demo ) {
			failed         = failed || slot.m_failure != run_status_t::ready;
			slot.m_failure = run_status_t::ready;
		}
		if( failed )
			++m_runs_revision;
	}

	run_status_t Boards::slot_demo( demo_slot_t& slot, const char* map, timer::comparison_t comparison, robot_t robot,
	                                char* path, std::size_t size, std::int32_t* ticks ) {
		map_board_t* board = m_enabled ? find_board( map ) : nullptr;
		if( !board || !path || size == 0 )
			return run_status_t::unknown;

		const std::size_t index = static_cast< std::size_t >( board - m_boards.data( ) );
		run_key_t         key{ };
		board_row_t       row{ };
		std::int32_t      run_ticks{ };
		bool              world_record{ };
		const bool        found = comparison == timer::comparison_t::personal_best
		                              ? own_run( index, key, row, run_ticks )
		                              : compared_run( index, comparison, key, row, run_ticks, world_record );
		if( !found )
			return run_status_t::unknown;

		// the demo of the player who was the same robot. until a demo of the
		// run says who was which, either may be the one.
		const leaderboard::board_entry_t* coop = robot != robot_t::none ? demo_entry( index, key.m_demo ) : nullptr;
		if( coop && coop->m_runner_count < 2 )
			coop = nullptr;
		if( coop && coop->m_roles )
			key.m_demo = coop->m_runners[ robot == robot_t::blue ? 0 : 1 ].m_demo_id;
		if( key.m_demo == 0 )
			return run_status_t::no_demo;

		// another run (a new PB, another comparison or player): its demo is
		// asked for anew. a download the cache holds ends at once.
		if( !same_run( key, slot.m_key ) ) {
			cancel_slot( slot );
			slot       = { };
			slot.m_key = key;
		}
		if( !slot.m_path.empty( ) ) {
			if( coop && !coop->m_roles )
				return run_status_t::no_demo;
			copy_text( path, size, slot.m_path.c_str( ) );
			if( ticks )
				*ticks = run_ticks;
			return run_status_t::ready;
		}
		if( slot.m_failure != run_status_t::ready )
			return slot.m_failure;
		if( slot.m_request == invalid_board_request ) {
			slot.m_request = m_sources.m_leaderboard ? m_sources.m_leaderboard->request_demo( key.m_demo, key.m_source )
			                                         : invalid_board_request;
			if( slot.m_request == invalid_board_request ) {
				slot.m_failure = run_status_t::download_failed;
				return slot.m_failure;
			}
		}

		return run_status_t::downloading;
	}

	void Boards::finish_slot_demo( demo_slot_t& slot, const board_result_t& result ) {
		slot.m_request = invalid_board_request;
		if( result.m_status == board_status_t::cancelled )
			return;

		++m_runs_revision;
		if( result.m_status == board_status_t::ok && !result.m_demo_path.empty( ) )
			slot.m_path = result.m_demo_path;
		if( !slot.m_path.empty( ) )
			learn_robots( slot.m_key.m_map, slot.m_key.m_demo, slot.m_path );
		else
			slot.m_failure = result.m_status == board_status_t::offline ? run_status_t::offline
			                                                            : run_status_t::download_failed;
	}

	bool Boards::be_row( const char* map, std::int32_t row ) {
		map_board_t* board = m_enabled ? find_board( map ) : nullptr;
		if( !board || !board->m_known || row < 0 )
			return false;

		if( static_cast< std::size_t >( row ) >= board->m_entries.size( ) )
			return false;

		const leaderboard::board_entry_t& entry = board->m_entries[ static_cast< std::size_t >( row ) ];
		copy_text( m_profile, entry.m_runners[ 0 ].m_profile );
		forget_player( );
		ask_scores( );
		++m_revision;
		++m_runs_revision;
		return true;
	}

	bool Boards::compare( const char* map, std::int32_t row ) {
		map_board_t* board = m_enabled ? find_board( map ) : nullptr;
		if( board && !board->m_known )
			ask( static_cast< std::size_t >( board - m_boards.data( ) ), false );
		if( !board || !board->m_known || row < 0 )
			return false;

		if( static_cast< std::size_t >( row ) >= board->m_entries.size( ) )
			return false;

		const std::size_t                 index  = static_cast< std::size_t >( board - m_boards.data( ) );
		const leaderboard::board_entry_t& entry  = board->m_entries[ static_cast< std::size_t >( row ) ];
		const board_row_t                 picked = entry_row( entry, row );
		chosen_run_t&                     chosen = m_chosen[ index ];
		chosen.m_key                             = entry_key( index, entry, board->m_source );
		chosen.m_row                             = picked;
		chosen.m_ticks                           = ticks_from_centiseconds( entry.m_score, default_interval_per_tick );
		chosen.m_set                             = true;

		// a download that failed is tried again when the run is picked again.
		const cached_run_t* known = m_runs.find( chosen.m_key );
		if( known && ( known->m_status == run_status_t::offline || known->m_status == run_status_t::download_failed ) )
			m_runs.forget( chosen.m_key );
		fetch_run( chosen.m_key, m_compare_fetch );
		++m_revision;
		++m_runs_revision;
		return true;
	}

	bool Boards::board_run( const char* map, timer::comparison_t comparison, timer::board_run_t& run ) {
		return find_run( map, comparison, run, m_own_fetch, m_compare_fetch );
	}

	bool Boards::view_run( const char* map, timer::comparison_t comparison, timer::board_run_t& run ) {
		return find_run( map, comparison, run, m_view_fetch, m_view_fetch );
	}

	Boards::run_fetch_t* Boards::run_fetch( board_request_id_t request ) noexcept {
		if( request == invalid_board_request )
			return nullptr;

		for( run_fetch_t* fetch : { &m_compare_fetch, &m_own_fetch, &m_view_fetch } ) {
			if( fetch->m_request == request )
				return fetch;
		}

		return nullptr;
	}

	bool Boards::find_run( const char* map, timer::comparison_t comparison, timer::board_run_t& run, run_fetch_t& own,
	                       run_fetch_t& compared ) {
		run.m_ticks        = no_time;
		run.m_label[ 0 ]   = '\0';
		run.m_split_count  = 0;
		run.m_path_count   = 0;
		map_board_t* board = m_enabled ? find_board( map ) : nullptr;
		if( !board )
			return false;

		const std::size_t index = static_cast< std::size_t >( board - m_boards.data( ) );
		run_key_t         key{ };
		board_row_t       row{ };
		bool              world_record{ };

		// the player's own run, the PB when it beats the local one.
		if( comparison == timer::comparison_t::personal_best ) {
			if( !own_run( index, key, row, run.m_ticks ) ) {
				ask( index, false );
				run.m_ticks = no_time;
				return false;
			}

			fill_run( key, row, row.m_entry == 0, run, own );
			return true;
		}

		if( !compared_run( index, comparison, key, row, run.m_ticks, world_record ) ) {
			// the WR's board isn't known yet: ask, so the next attempt has it.
			if( comparison == timer::comparison_t::world_record || comparison == timer::comparison_t::board_run )
				ask( index, false );
			run.m_ticks = no_time;
			return false;
		}

		fill_run( key, row, world_record, run, compared );
		return true;
	}

	// what the timer measures against for one run: its label, and its splits
	// or path once known. any board entry's run works the same way.
	void Boards::fill_run( const run_key_t& key, const board_row_t& row, bool world_record, timer::board_run_t& run,
	                       run_fetch_t& fetch ) {
		if( world_record )
			std::snprintf( run.m_label, sizeof( run.m_label ), "%s (WR)", row.m_name );
		else
			std::snprintf( run.m_label, sizeof( run.m_label ), "%s (%s)", row.m_name, row.m_rank );

		const cached_run_t* cached = known_run( key, fetch );
		if( !cached )
			return;

		if( cached->m_status == run_status_t::ready && run.m_splits ) {
			run.m_split_count = cached->m_count < run.m_split_capacity ? cached->m_count : run.m_split_capacity;
			for( std::size_t split = 0; split < run.m_split_count; ++split )
				run.m_splits[ split ] = cached->m_splits[ split ];
		}
		if( cached->m_status == run_status_t::path_only && run.m_path ) {
			run.m_path_count = cached->m_path.size( ) < run.m_path_capacity ? cached->m_path.size( )
			                                                                : run.m_path_capacity;
			if( run.m_path_count > 0 )
				std::memcpy( run.m_path, cached->m_path.data( ), run.m_path_count * sizeof( timer::path_point_t ) );
		}
	}

	bool Boards::board_run_status( const char* map, timer::comparison_t comparison, char* line, std::size_t size ) {
		map_board_t* board = m_enabled ? find_board( map ) : nullptr;
		if( !board || !line || size == 0 )
			return false;

		run_key_t    key{ };
		board_row_t  row{ };
		std::int32_t ticks{ };
		bool         world_record{ };
		if( !compared_run( static_cast< std::size_t >( board - m_boards.data( ) ), comparison, key, row, ticks,
		                   world_record ) )
			return false;

		const cached_run_t* run = known_run( key, m_compare_fetch );
		char                note[ 96 ];
		format_run_status( run ? run->m_status : run_status_t::unknown, run ? run->m_count : 0,
		                   run && run->m_from_board, note, sizeof( note ) );
		std::snprintf( line, size, "%s %s (%s): %s", row.m_name, row.m_time, row.m_rank, note );
		for( std::size_t split = 0; run && run->m_status == run_status_t::ready && split < run->m_count; ++split ) {
			char       time[ 16 ];
			const auto used = std::strlen( line );
			timer::format_time( run->m_splits[ split ].m_ticks, time, sizeof( time ) );
			std::snprintf( line + used, size - used, "%s%s %s", split == 0 ? "; " : ", ", run->m_splits[ split ].m_name,
			               time );
		}
		if( run && run->m_status == run_status_t::path_only ) {
			const auto used = std::strlen( line );
			std::snprintf( line + used, size - used, "; path %u points",
			               static_cast< unsigned >( run->m_path.size( ) ) );
		}

		return true;
	}

	// the panel's compare line, and the compared row.
	void Boards::compare_panel( std::size_t index, timer::comparison_t comparison, board_panel_t& panel ) {
		// not comparing against a board run: what Compare does.
		run_key_t    key{ };
		board_row_t  row{ };
		std::int32_t ticks{ };
		bool         world_record{ };
		if( !compared_run( index, comparison, key, row, ticks, world_record ) ) {
			copy_text( panel.m_compare, "Pick a run to race its splits." );
			copy_text( panel.m_compare_note, "" );
			return;
		}

		const cached_run_t* run = known_run( key, m_compare_fetch );
		panel.m_comparing       = true;
		std::snprintf( panel.m_compare, sizeof( panel.m_compare ), "Your splits compare against %s \xC2\xB7 %s (%s)",
		               row.m_name, row.m_time, row.m_rank );
		format_run_status( run ? run->m_status : run_status_t::unknown, run ? run->m_count : 0,
		                   run && run->m_from_board, panel.m_compare_note, sizeof( panel.m_compare_note ) );

		const map_board_t& board = m_boards[ index ];
		for( std::size_t shown = 0; shown < panel.m_count; ++shown ) {
			board_row_t&      candidate = panel.m_rows[ shown ];
			const std::size_t entry     = static_cast< std::size_t >( candidate.m_entry );
			if( entry < board.m_entries.size( ) )
				candidate.m_compared = same_row( key, row, entry_key( index, board.m_entries[ entry ], board.m_source ),
				                                 candidate );
		}
	}
}

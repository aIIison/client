#include "board_runs.h"

#include "boards.h"
#include "checkpoints.h"
#include "cm_maps.h"
#include "demo_rules.h"
#include "demo_files/demo_runner.h"
#include "files.h"
#include "text.h"
#include "triggers/triggers.h"

#include <algorithm>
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
		case run_status_t::ready: {
			const char* origin = from_board ? "board" : "run's demo";
			const char* word   = split_count == 1 ? "split" : "splits";
			std::snprintf( buffer, size, "%u %s from the %s", static_cast< unsigned >( split_count ), word, origin );

			return;
		}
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

	// -- the boards' segments --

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
			const bool inherits = rule.m_action == triggers::action_t::inherit;
			return ( inherits ? set.m_default_action : rule.m_action ) == triggers::action_t::split;
		}

		// an older category's name for one player's split, as today's sets write it: "Ground B" and "Start Catapult -
		// Blue" become "<checkpoint> Blue". empty for any other name. "Flags 1" and "Flags 2" are the first and the
		// second player to flag, not a colour, so they stay unmatched.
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
		bool splits_per_player( const triggers::trigger_set_t& set ) noexcept {
			for( const triggers::rule_t& rule : set.m_rules ) {
				player_split_t player{ };
				if( player_split( rule.m_name.c_str( ), player ) )
					return true;
			}

			return false;
		}

		// the splits matched so far, in run order.
		struct split_list_t {
			split_t*    m_splits;
			std::size_t m_capacity;
			std::size_t m_count;

			void add( const char* name, std::int64_t ticks ) noexcept {
				split_t& split = m_splits[ m_count++ ];
				copy_text( split.m_name, name );
				split.m_ticks = static_cast< std::int32_t >( ticks );
			}
		};

		// adds the split of the rule called name; false without one, or when
		// it has its split already.
		bool match_name( const triggers::trigger_set_t& set, const char* name, std::int64_t ticks,
		                 split_list_t& matched ) noexcept {
			for( const triggers::rule_t& rule : set.m_rules ) {
				if( !split_rule( set, rule ) || rule.m_name != name )
					continue;

				if( timer::find_split( matched.m_splits, matched.m_count, name ) )
					continue;

				matched.add( name, ticks );
				return true;
			}

			return false;
		}

		// a guess for renamed rules: the segments and the split rules are in
		// the same order, and the finish comes last.
		void match_in_order( const triggers::trigger_set_t& set, const leaderboard::segment_t* segments,
		                     split_list_t& matched ) noexcept {
			std::int64_t ticks{ };

			for( const triggers::rule_t& rule : set.m_rules ) {
				if( !split_rule( set, rule ) || matched.m_count >= matched.m_capacity )
					continue;

				ticks += segments[ matched.m_count ].m_ticks;
				matched.add( rule.m_name.c_str( ), ticks );
			}
		}
	}

	std::size_t match_segments( const triggers::trigger_set_t& set, const leaderboard::segment_t* segments,
	                            std::size_t count, split_t* splits, std::size_t capacity ) {
		if( !segments || !splits || capacity == 0 )
			return 0;

		// match by name, each split at the time its segment ended.
		split_list_t matched{ splits, capacity, 0 };
		std::int64_t ticks{ };

		for( std::size_t index = 0; index < count && matched.m_count < capacity; ++index ) {
			ticks += segments[ index ].m_ticks;

			const char* name = segment_rule( segments[ index ].m_name, set.m_name );
			if( match_name( set, name, ticks, matched ) )
				continue;

			// an older category's name for one player's split.
			const std::string alias = player_alias( name );
			if( !alias.empty( ) )
				match_name( set, alias.c_str( ), ticks, matched );
		}

		if( matched.m_count > 0 )
			return matched.m_count;

		// is there one segment per split rule, and one for the finish?
		std::size_t rules{ };

		for( const triggers::rule_t& rule : set.m_rules )
			rules += split_rule( set, rule ) ? 1 : 0;

		if( rules == 0 || count != rules + 1 )
			return 0;

		// no guess when the demo gives the exact times, or when the two players'
		// splits change order from run to run.
		if( triggers::replayable( set ) || splits_per_player( set ) )
			return 0;

		match_in_order( set, segments, matched );
		return matched.m_count;
	}

	bool any_rule_splits( const triggers::trigger_set_t& set ) noexcept {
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

	// -- the cache --

	const cached_run_t* RunCache::find( const run_key_t& key ) const noexcept {
		for( const cached_run_t& run : m_runs ) {
			if( run.m_used != 0 && same_run( run.m_key, key ) )
				return &run;
		}

		return nullptr;
	}

	cached_run_t& RunCache::take( const run_key_t& key ) noexcept {
		cached_run_t* oldest = &m_runs[ 0 ];

		// the run's own entry, when it is kept.
		for( cached_run_t& run : m_runs ) {
			if( run.m_used != 0 && same_run( run.m_key, key ) ) {
				run.m_used = ++m_clock;
				return run;
			}

			if( run.m_used < oldest->m_used )
				oldest = &run;
		}

		// else the one unused for longest makes room.
		oldest->m_key        = key;
		oldest->m_status     = run_status_t::unknown;
		oldest->m_count      = 0;
		oldest->m_from_board = false;
		oldest->m_path.clear( );
		oldest->m_used = ++m_clock;

		return *oldest;
	}

	void RunCache::use( const run_key_t& key ) noexcept {
		if( find( key ) )
			take( key );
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

	// -- reading a demo --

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

	namespace {
		std::vector< triggers::replay_point_t > replay_points(
		    const std::vector< demos::demo_position_t >& positions ) {
			std::vector< triggers::replay_point_t > points( positions.size( ) );

			for( std::size_t index = 0; index < positions.size( ); ++index ) {
				points[ index ].m_tick     = positions[ index ].m_tick;
				points[ index ].m_position = positions[ index ].m_origin;
			}

			return points;
		}
	}

	run_status_t replay_demo( const demo_replay_t& demo, replayed_run_t& run ) {
		run = { };

		if( !demo.m_path || !demo.m_user_data || !demo.m_map || !demo.m_splits )
			return run_status_t::unreadable;

		// read the demo.
		std::string bytes;

		if( !read_file( demo.m_path, bytes ) )
			return run_status_t::unreadable;

		// where was the player on each tick of the run?
		const auto*                           data    = reinterpret_cast< const std::uint8_t* >( bytes.data( ) );
		const cm_map_t*                       chamber = find_cm_map( demo.m_map );
		std::vector< demos::demo_position_t > positions;

		if( !demos::read_run_positions( data, bytes.size( ), chamber != nullptr, demo.m_final_ticks, positions ) ||
		    positions.empty( ) )
			return run_status_t::unreadable;

		run.m_start = positions.front( ).m_tick;

		// replay the positions through the chamber's split triggers.
		triggers::trigger_set_t set;
		std::string             error;

		const bool loaded = triggers::load_for_map( demo.m_user_data, demo.m_map, set, error );
		if( loaded ) {
			const std::vector< triggers::replay_point_t > points = replay_points( positions );

			// when did the rules on buttons, portals and other entities fire?
			std::vector< triggers::replay_event_t > events;
			std::vector< judgement_t >              judged;
			demo_rule_events( data, bytes.size( ), positions, set, demo.m_map, demo.m_game_root, judged, events );

			// the splits are right only when what starts and pauses the run could be judged.
			if( judged_enough( set, judged ) )
				run.m_count = triggers::replay_splits( set, timer::cm_category, points.data( ), points.size( ),
				                                       events.data( ), events.size( ), demo.m_splits, demo.m_capacity );
			else
				judged.assign( set.m_rules.size( ), judgement_t::unjudged );

			run.m_unjudged = unjudged_names( set, judged );

			if( run.m_count > 0 )
				return run_status_t::ready;
		}

		// no splits: the pace against the run's path is what is left.
		demo_path( positions.data( ), positions.size( ), run.m_path );

		if( !run.m_path.empty( ) )
			return run_status_t::path_only;

		return loaded ? run_status_t::not_replayable : run_status_t::no_triggers;
	}

	// -- the worker --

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
		// tell the worker to stop.
		{
			const std::lock_guard lock{ m_mutex };
			m_stop = true;
		}

		m_wake.notify_all( );

		// wait until it did.
		if( m_worker.joinable( ) )
			m_worker.join( );

		// nothing it read or was to read is kept.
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

		// the thread starts with the first job: comparing against no board run costs none.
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

			// a job slot that is free; none means the queue is full.
			const auto job = std::find_if( m_jobs.begin( ), m_jobs.end( ),
			                               []( const job_t& known ) { return known.m_state == slot_t::free; } );
			if( job == m_jobs.end( ) )
				return false;

			job->m_key = key;
			job->m_path.swap( path );
			job->m_segments.swap( segments );
			job->m_final_ticks = final_ticks;
			job->m_state       = slot_t::queued;
			job->m_order       = ++m_order;
		}

		// wake the worker for it.
		++m_pending;
		m_wake.notify_one( );

		return true;
	}

	bool RunReader::take( RunCache& cache, run_key_t& key ) {
		if( m_pending == 0 )
			return false;

		// the worker has the queue: try again on the next frame.
		std::unique_lock lock{ m_mutex, std::try_to_lock };
		if( !lock.owns_lock( ) )
			return false;

		job_t* done = oldest_job( slot_t::done );
		if( !done )
			return false;

		// its splits go into the cache.
		cached_run_t& run = cache.take( done->m_key );
		run.m_status      = done->m_status;
		run.m_count       = done->m_count;
		run.m_from_board  = done->m_path.empty( );

		std::copy_n( done->m_splits.begin( ), done->m_count, run.m_splits.begin( ) );

		// the path moves into the cache; the job keeps the cache's old one.
		run.m_path.swap( done->m_run_path );
		key = done->m_key;

		// the job's slot is free again.
		done->m_state = slot_t::free;
		done->m_path.clear( );
		done->m_segments.clear( );
		done->m_run_path.clear( );
		--m_pending;

		return true;
	}

	RunReader::job_t* RunReader::oldest_job( slot_t state ) noexcept {
		job_t* oldest = nullptr;

		for( job_t& job : m_jobs ) {
			if( job.m_state == state && ( !oldest || job.m_order < oldest->m_order ) )
				oldest = &job;
		}

		return oldest;
	}

	// one job at a time, oldest first; the queue's lock is never held
	// while a file is read.
	void RunReader::work( ) {
		for( ;; ) {
			job_t* job = nullptr;

			// wait for a job, and take the oldest.
			{
				std::unique_lock lock{ m_mutex };
				m_wake.wait( lock, [ this ] { return m_stop || oldest_job( slot_t::queued ); } );

				if( m_stop )
					return;

				job          = oldest_job( slot_t::queued );
				job->m_state = slot_t::working;
			}

			// work it out; a file too big to hold in memory is one that can't be read.
			std::size_t  count{ };
			run_status_t status{ };

			try {
				status = read_job( *job, count );
			} catch( const std::bad_alloc& ) {
				status = unread_status( *job );
				count  = 0;
				job->m_run_path.clear( );
			}

			// hand it to the game thread.
			const std::lock_guard lock{ m_mutex };
			job->m_status = status;
			job->m_count  = count;
			job->m_state  = slot_t::done;
		}
	}

	// what a job without a result ends as: segments send the run on to its demo.
	run_status_t RunReader::unread_status( const job_t& job ) noexcept {
		return job.m_path.empty( ) ? run_status_t::unmatched : run_status_t::unreadable;
	}

	run_status_t RunReader::read_job( job_t& job, std::size_t& count ) const {
		const std::int32_t map = job.m_key.m_map;
		if( map < 0 || static_cast< std::size_t >( map ) >= cm_map_count )
			return unread_status( job );

		const char* file = cm_maps[ map ].m_file;

		// the boards' segments.
		if( job.m_path.empty( ) )
			return board_splits( m_user_data.c_str( ), file, job.m_segments.data( ), job.m_segments.size( ),
			                     job.m_splits.data( ), job.m_splits.size( ), count );

		// a demo.
		demo_replay_t demo{ };
		demo.m_path        = job.m_path.c_str( );
		demo.m_user_data   = m_user_data.c_str( );
		demo.m_map         = file;
		demo.m_final_ticks = job.m_final_ticks;
		demo.m_splits      = job.m_splits.data( );
		demo.m_capacity    = job.m_splits.size( );

		replayed_run_t     run;
		const run_status_t status = replay_demo( demo, run );

		count          = run.m_count;
		job.m_run_path = std::move( run.m_path );
		return status;
	}
}

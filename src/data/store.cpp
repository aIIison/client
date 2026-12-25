#include "store_impl.h"

#include "store_schema.h"
#include "text.h"

#include <cstring>
#include <filesystem>
#include <system_error>

// the store as the rest of the client sees it: opening and closing, queueing writes for the worker, and
// reading from the cache.

namespace p2sr {
	using store_database::field;
	using store_database::Statement;

	namespace {
		// the pool covers a burst of resets; more jobs are allocated only when the worker is stuck behind a
		// slow disk.
		constexpr std::size_t job_pool_size{ 32 };
		constexpr std::size_t queue_capacity{ 1024 };
	}

	// -- the queue --

	// queue a write; dropped when the store isn't open.
	template < typename fill_t >
	void Store::impl_t::enqueue( job_kind_t kind, const fill_t& fill ) {
		if( !m_opened.load( std::memory_order_acquire ) )
			return;

		{
			const std::lock_guard lock{ m_queue_mutex };

			if( !m_running || m_stop )
				return;

			// a job from the pool, or a new one when all are in use.
			job_t* job{ };

			if( m_free.empty( ) ) {
				m_jobs.push_back( std::make_unique< job_t >( ) );
				job = m_jobs.back( ).get( );
			}
			else {
				job = m_free.back( );
				m_free.pop_back( );
			}

			// let the caller fill it, and queue it.
			job->m_kind = kind;
			fill( *job );
			m_pending.push_back( job );
			++m_queued;
		}

		m_wake.notify_one( );
	}

	// -- what the writes put in a job --

	void Store::impl_t::job_t::set_attempt( const attempt_t& attempt, const split_t* splits, std::size_t split_count,
	                                        const split_t& finish ) {
		m_attempt = attempt;
		m_finish  = finish;
		m_splits.assign( splits, splits + split_count );
	}

	void Store::impl_t::job_t::set_response( const char* key, const char* body, std::size_t size,
	                                         std::int64_t fetched_at ) {
		m_owner = key;
		m_value.assign( body ? body : "", size );
		m_time = fetched_at;
	}

	// no value removes the key.
	void Store::impl_t::job_t::set_mod_value( const char* mod_id, const char* key, const char* value ) {
		m_owner = mod_id;
		m_key   = key;
		m_value = value ? value : "";
		m_erase = !value;
	}

	void Store::impl_t::job_t::set_board_import( const char* category, std::unique_ptr< import_t > import ) {
		m_owner  = category;
		m_import = std::move( import );
	}

	// no category removes the source's imports in every one.
	void Store::impl_t::job_t::set_removed_import( const char* source, const char* category ) {
		m_owner = source;
		m_key   = category ? category : "";
	}

	// the run that runs( ) gives with this id; false without one.
	bool Store::impl_t::listed_run( std::int64_t id, run_t& found ) {
		const std::lock_guard lock{ m_cache_mutex };

		for( const chamber_t& chamber : m_cache.m_chambers ) {
			for( const run_t& run : chamber.m_runs ) {
				if( run.m_id != id )
					continue;

				found = run;
				return true;
			}
		}

		return false;
	}

	// -- waiting for the worker --

	// block until every write queued before the call is on disk.
	void Store::impl_t::wait_for_writes( ) {
		std::unique_lock    lock{ m_queue_mutex };
		const std::uint64_t target = m_queued;
		m_done.wait( lock, [ & ] { return m_completed >= target || !m_running; } );
	}

	// -- opening and closing --

	Store::~Store( ) {
		close( );
	}

	Store::Store( ) : m_impl{ std::make_unique< impl_t >( ) } {
	}

	bool Store::open( const char* folder ) {
		close( );

		if( !folder || !folder[ 0 ] )
			return false;

		// the caller owns the user data folder and creates it; a folder that isn't there is a wrong path,
		// not a place to start a new history.
		std::error_code             error;
		const std::filesystem::path directory = std::filesystem::u8path( folder );
		if( !std::filesystem::is_directory( directory, error ) )
			return false;

		impl_t& impl = *m_impl;
		impl.m_path  = ( directory / store_file_name ).u8string( );

		// the first time, make the job pool.
		if( impl.m_jobs.empty( ) ) {
			impl.m_jobs.reserve( job_pool_size );
			impl.m_free.reserve( queue_capacity );
			impl.m_pending.reserve( queue_capacity );
			impl.m_batch.reserve( queue_capacity );

			for( std::size_t index = 0; index < job_pool_size; ++index ) {
				impl.m_jobs.push_back( std::make_unique< impl_t::job_t >( ) );
				impl.m_free.push_back( impl.m_jobs.back( ).get( ) );
			}
		}

		// nothing is left of a store that was open before.
		{
			const std::lock_guard lock{ impl.m_queue_mutex };
			impl.m_stop      = false;
			impl.m_started   = false;
			impl.m_running   = false;
			impl.m_queued    = 0;
			impl.m_completed = 0;
		}

		impl.m_session_id    = 0;
		impl.m_session_ticks = 0;

		// the worker opens the database; wait until it says how that went.
		try {
			impl.m_worker = std::thread{ [ &impl ] { impl.run( ); } };
		} catch( const std::system_error& ) {
			return false;
		}

		bool running{ };
		{
			std::unique_lock lock{ impl.m_queue_mutex };
			impl.m_done.wait( lock, [ &impl ] { return impl.m_started; } );
			running = impl.m_running;
		}

		// it couldn't, and is ending.
		if( !running ) {
			impl.m_worker.join( );
			return false;
		}

		impl.m_opened.store( true, std::memory_order_release );
		impl.m_revision.fetch_add( 1, std::memory_order_release );

		return true;
	}

	void Store::close( ) {
		impl_t& impl = *m_impl;
		if( !impl.m_worker.joinable( ) )
			return;

		// new writes are dropped from here on; queued ones still land.
		impl.m_opened.store( false, std::memory_order_release );
		{
			const std::lock_guard lock{ impl.m_queue_mutex };
			impl.m_stop = true;
		}

		impl.m_wake.notify_all( );
		impl.m_worker.join( );

		// a closed store reads as empty.
		{
			const std::lock_guard lock{ impl.m_cache_mutex };
			impl.m_cache = { };
			impl.m_board_pbs.clear( );
		}

		{
			const std::lock_guard lock{ impl.m_mod_mutex };
			impl.m_mod_values.clear( );
		}

		impl.m_revision.fetch_add( 1, std::memory_order_release );
	}

	bool Store::opened( ) const noexcept {
		return m_impl->m_opened.load( std::memory_order_acquire );
	}

	std::uint32_t Store::revision( ) const noexcept {
		return m_impl->m_revision.load( std::memory_order_acquire );
	}

	// -- what the player's own play writes --

	void Store::begin_session( std::int64_t started_at ) {
		m_impl->enqueue( impl_t::job_kind_t::session, [ & ]( impl_t::job_t& job ) { job.m_time = started_at; } );
	}

	void Store::record_attempt( const attempt_t& attempt, const split_t* splits, std::size_t split_count ) {
		// an attempt needs a chamber and a time.
		if( !attempt.m_map[ 0 ] || !attempt.m_category[ 0 ] || attempt.m_ticks < 0 )
			return;

		if( split_count && !splits )
			return;

		// a finished attempt's last split without a time of its own is the finish: no split, but the segment
		// up to it has a gold.
		split_t    finish{ };
		const bool finished = attempt.m_result == attempt_result_t::finished;

		if( finished && split_count > 1 && splits[ split_count - 1 ].m_ticks == no_time ) {
			finish         = splits[ --split_count ];
			finish.m_ticks = attempt.m_ticks;
		}

		// splits beyond the record's capacity are dropped rather than the whole attempt.
		const std::size_t count = std::min( split_count, max_store_splits );
		if( count < split_count )
			finish = { };

		m_impl->enqueue( impl_t::job_kind_t::attempt,
		                 [ & ]( impl_t::job_t& job ) { job.set_attempt( attempt, splits, count, finish ); } );
	}

	void Store::record_demo( const demo_t& demo ) {
		if( !demo.m_file[ 0 ] )
			return;

		m_impl->enqueue( impl_t::job_kind_t::demo, [ & ]( impl_t::job_t& job ) { job.m_demo = demo; } );
	}

	void Store::forget_demo( const char* file ) {
		if( !file || !file[ 0 ] )
			return;

		demo_t forgotten{ };
		copy_text( forgotten.m_file, file );

		m_impl->enqueue( impl_t::job_kind_t::forget_demo, [ & ]( impl_t::job_t& job ) { job.m_demo = forgotten; } );
	}

	void Store::forget_run( std::int64_t id ) {
		// SQLite gives the id of a deleted run out again, so the job names the run by its time and start too.
		run_t run{ };
		if( !m_impl->listed_run( id, run ) )
			return;

		m_impl->enqueue( impl_t::job_kind_t::forget_run, [ & ]( impl_t::job_t& job ) { job.m_run = run; } );
	}

	// -- reading from the cache --

	bool Store::chamber( const char* map, const char* category, chamber_stats_t& stats ) const {
		stats = impl_t::empty_stats( );

		if( !map || !category )
			return false;

		// another timer's attempts count with the player's own.
		const std::lock_guard    lock{ m_impl->m_cache_mutex };
		const impl_t::chamber_t* chamber = m_impl->find_chamber( map, category );
		if( chamber ) {
			stats = chamber->m_stats;
			stats.m_attempts += chamber->m_import_attempts;
			stats.m_finished += chamber->m_import_finished;
		}

		// the board's PB is the boards' answer of this start or the imported one.
		const std::int32_t imported_board_pb = chamber ? chamber->m_board_pb_ticks : no_time;
		const std::int32_t other_timer_pb    = chamber ? chamber->m_import_pb_ticks : no_time;

		stats.m_local_pb_ticks = stats.m_pb_ticks;
		stats.m_board_pb_ticks = impl_t::better_time( m_impl->board_pb( map, category ), imported_board_pb );

		// the PB is the best of them all.
		stats.m_pb_ticks = impl_t::better_time( stats.m_local_pb_ticks, stats.m_board_pb_ticks );
		stats.m_pb_ticks = impl_t::better_time( stats.m_pb_ticks, other_timer_pb );

		return chamber || stats.m_board_pb_ticks != no_time;
	}

	bool Store::session( session_stats_t& stats ) const {
		const std::lock_guard lock{ m_impl->m_cache_mutex };
		stats = m_impl->m_cache.m_in_session ? m_impl->m_cache.m_session : session_stats_t{ };

		return m_impl->m_cache.m_in_session;
	}

	std::size_t Store::history( const char* map, const char* category, std::int32_t* ticks,
	                            std::size_t capacity ) const {
		if( !map || !category || !ticks )
			return 0;

		const std::lock_guard    lock{ m_impl->m_cache_mutex };
		const impl_t::chamber_t* chamber = m_impl->find_chamber( map, category );
		if( !chamber )
			return 0;

		// the newest capacity times, still oldest first.
		const std::size_t count = std::min( capacity, chamber->m_history.size( ) );
		std::copy( chamber->m_history.end( ) - static_cast< std::ptrdiff_t >( count ), chamber->m_history.end( ),
		           ticks );

		return count;
	}

	std::size_t Store::reset_segments( const char* map, const char* category, std::uint32_t* counts,
	                                   std::size_t capacity ) const {
		if( !map || !category )
			return 0;

		if( !counts || !capacity )
			return 0;

		const std::lock_guard    lock{ m_impl->m_cache_mutex };
		const impl_t::chamber_t* chamber = m_impl->find_chamber( map, category );
		if( !chamber )
			return 0;

		// segments past capacity fold into the last one.
		const std::vector< std::uint32_t >& resets = chamber->m_resets;
		const std::size_t                   count  = std::min( capacity, resets.size( ) );
		std::fill( counts, counts + count, 0u );

		for( std::size_t segment = 0; segment < resets.size( ); ++segment )
			counts[ std::min( segment, count - 1 ) ] += resets[ segment ];

		return count;
	}

	std::size_t Store::pb_splits( const char* map, const char* category, split_t* splits, std::size_t capacity ) const {
		if( !map || !category || !splits )
			return 0;

		const std::lock_guard    lock{ m_impl->m_cache_mutex };
		const impl_t::chamber_t* chamber = m_impl->find_chamber( map, category );
		if( !chamber )
			return 0;

		// an imported PB's splits while it is faster than the local one.
		const std::int32_t            other_timer_pb = chamber->m_import_pb_ticks;
		const bool                    imported       = other_timer_pb != no_time && impl_t::beats( other_timer_pb, chamber->m_stats.m_pb_ticks );
		const std::vector< split_t >& pb             = imported ? chamber->m_import_pb_splits : chamber->m_pb_splits;
		const std::size_t             count          = std::min( capacity, pb.size( ) );
		std::copy_n( pb.begin( ), count, splits );

		return count;
	}

	std::size_t Store::gold_splits( const char* map, const char* category, split_t* splits,
	                                std::size_t capacity ) const {
		if( !map || !category || !splits )
			return 0;

		const std::lock_guard    lock{ m_impl->m_cache_mutex };
		const impl_t::chamber_t* chamber = m_impl->find_chamber( map, category );
		if( !chamber )
			return 0;

		// the local golds, in their order.
		std::size_t count = std::min( capacity, chamber->m_golds.size( ) );
		std::copy_n( chamber->m_golds.begin( ), count, splits );
		const std::size_t local = count;

		// an imported one makes the gold of its name faster; names only it has come after them.
		for( const split_t& gold : chamber->m_import_golds ) {
			split_t* const end = splits + local;

			split_t* const found = std::find_if(
			    splits, end, [ & ]( const split_t& split ) { return std::strcmp( split.m_name, gold.m_name ) == 0; } );
			if( found != end )
				found->m_ticks = std::min( found->m_ticks, gold.m_ticks );
			else if( count < capacity )
				splits[ count++ ] = gold;
		}

		return count;
	}

	std::size_t Store::pb_history( const char* map, const char* category, pb_t* pbs, std::size_t capacity ) const {
		if( !map || !category || !pbs )
			return 0;

		const std::lock_guard    lock{ m_impl->m_cache_mutex };
		const impl_t::chamber_t* chamber = m_impl->find_chamber( map, category );
		if( !chamber )
			return 0;

		const std::size_t count = std::min( capacity, chamber->m_pbs.size( ) );
		std::copy_n( chamber->m_pbs.begin( ), count, pbs );

		return count;
	}

	std::size_t Store::runs( const char* map, const char* category, run_t* runs, std::size_t capacity ) const {
		if( !map || !category || !runs )
			return 0;

		const std::lock_guard    lock{ m_impl->m_cache_mutex };
		const impl_t::chamber_t* chamber = m_impl->find_chamber( map, category );
		if( !chamber )
			return 0;

		const std::size_t count = std::min( capacity, chamber->m_runs.size( ) );
		std::copy_n( chamber->m_runs.begin( ), count, runs );

		return count;
	}

	std::size_t Store::recent_pbs( pb_t* pbs, std::size_t capacity ) const {
		if( !pbs )
			return 0;

		const std::lock_guard lock{ m_impl->m_cache_mutex };
		const std::size_t     count = std::min( capacity, m_impl->m_cache.m_recent_pbs.size( ) );
		std::copy_n( m_impl->m_cache.m_recent_pbs.begin( ), count, pbs );

		return count;
	}

	std::size_t Store::demos( const char* map, demo_t* demos, std::size_t capacity ) const {
		if( !demos )
			return 0;

		const std::lock_guard lock{ m_impl->m_cache_mutex };
		std::size_t           count{ };

		for( const demo_t& demo : m_impl->m_cache.m_demos ) {
			if( count == capacity )
				break;

			if( !map || std::strcmp( demo.m_map, map ) == 0 )
				demos[ count++ ] = demo;
		}

		return count;
	}

	// -- the boards' responses and the mods' values --

	void Store::cache_response( const char* key, const char* body, std::size_t size, std::int64_t fetched_at ) {
		if( !key || !key[ 0 ] )
			return;

		if( size && !body )
			return;

		m_impl->enqueue( impl_t::job_kind_t::board,
		                 [ & ]( impl_t::job_t& job ) { job.set_response( key, body, size, fetched_at ); } );
	}

	bool Store::cached_response( const char* key, std::string& body, std::int64_t& fetched_at ) const {
		body.clear( );
		fetched_at = 0;

		if( !key || !key[ 0 ] || !opened( ) )
			return false;

		// a response cached just before must be found.
		m_impl->wait_for_writes( );

		const std::lock_guard lock{ m_impl->m_reader_mutex };

		if( !m_impl->m_reader )
			return false;

		Statement select{ m_impl->m_reader, "select body, fetched_at from board_cache where key = ?" };
		select.bind( 1, std::string{ key } );

		if( select.step( ) != SQLITE_ROW )
			return false;

		body       = select.blob( 0 );
		fetched_at = select.integer( 1 );

		return true;
	}

	void Store::mod_set( const char* mod_id, const char* key, const char* value ) {
		if( !mod_id || !mod_id[ 0 ] )
			return;

		if( !key || !key[ 0 ] )
			return;

		if( !opened( ) )
			return;

		// the mod's own map changes right away, so its next mod_get sees the value; the disk catches up on
		// the worker.
		{
			const impl_t::mod_key_t name{ mod_id, key };
			const std::lock_guard   lock{ m_impl->m_mod_mutex };

			if( value )
				m_impl->m_mod_values[ name ] = value;
			else
				m_impl->m_mod_values.erase( name );
		}

		m_impl->enqueue( impl_t::job_kind_t::mod_value,
		                 [ & ]( impl_t::job_t& job ) { job.set_mod_value( mod_id, key, value ); } );
		m_impl->m_revision.fetch_add( 1, std::memory_order_release );
	}

	bool Store::mod_get( const char* mod_id, const char* key, std::string& value ) const {
		value.clear( );

		if( !mod_id || !key )
			return false;

		const impl_t::mod_key_t name{ mod_id, key };
		const std::lock_guard   lock{ m_impl->m_mod_mutex };

		const auto found = m_impl->m_mod_values.find( name );
		if( found == m_impl->m_mod_values.end( ) )
			return false;

		value = found->second;
		return true;
	}

	// -- times from the boards and from another timer --

	void Store::set_board_pbs( const char* category, const board_pb_t* pbs, std::size_t count ) {
		if( !category || !category[ 0 ] || !opened( ) )
			return;

		if( count && !pbs )
			return;

		// the other categories' times stay.
		std::vector< impl_t::board_time_t > times;
		{
			const std::lock_guard lock{ m_impl->m_cache_mutex };

			for( const impl_t::board_time_t& time : m_impl->m_board_pbs )
				if( time.m_category != category )
					times.push_back( time );
		}

		// this one's are replaced, each map once at its best time.
		for( std::size_t index = 0; index < count; ++index ) {
			const board_pb_t& pb = pbs[ index ];
			if( !pb.m_map[ 0 ] || pb.m_ticks < 0 )
				continue;

			const std::string map = field( pb.m_map );

			const auto known = std::find_if( times.begin( ), times.end( ), [ & ]( const impl_t::board_time_t& time ) {
				return time.m_category == category && time.m_map == map;
			} );

			if( known == times.end( ) )
				times.push_back( { category, map, pb.m_ticks } );
			else
				known->m_ticks = std::min( known->m_ticks, pb.m_ticks );
		}

		std::sort( times.begin( ), times.end( ), impl_t::board_time_t::before );

		// screens rebuild only when a time changed.
		{
			const std::lock_guard lock{ m_impl->m_cache_mutex };

			std::vector< impl_t::board_time_t >& known = m_impl->m_board_pbs;
			if( std::equal( times.begin( ), times.end( ), known.begin( ), known.end( ), impl_t::board_time_t::same ) )
				return;

			known = std::move( times );
		}

		m_impl->m_revision.fetch_add( 1, std::memory_order_release );
	}

	void Store::import_board( const char* category, rows_t< board_pb_t > pbs, rows_t< pb_t > history,
	                          rows_t< board_gold_t > golds ) {
		if( !category || !category[ 0 ] || !opened( ) )
			return;

		if( !pbs.valid( ) || !history.valid( ) || !golds.valid( ) )
			return;

		// rows without a chamber, a time or a name are left out.
		auto data = std::make_unique< impl_t::import_t >( );

		for( const board_pb_t& pb : pbs )
			if( pb.m_map[ 0 ] && pb.m_ticks >= 0 )
				data->m_pbs.push_back( pb );

		for( const pb_t& pb : history )
			if( pb.m_map[ 0 ] && pb.m_ticks >= 0 )
				data->m_history.push_back( pb );

		for( const board_gold_t& gold : golds )
			if( gold.m_map[ 0 ] && gold.m_segment.m_name[ 0 ] && gold.m_segment.m_ticks >= 0 )
				data->m_golds.push_back( gold );

		m_impl->enqueue( impl_t::job_kind_t::board_import,
		                 [ & ]( impl_t::job_t& job ) { job.set_board_import( category, std::move( data ) ); } );
	}

	void Store::import_splits( const splits_import_t& import, rows_t< split_t > pb_splits, rows_t< split_t > golds,
	                           rows_t< pb_t > history ) {
		if( !opened( ) )
			return;

		if( !import.m_source[ 0 ] || !import.m_map[ 0 ] || !import.m_category[ 0 ] )
			return;

		if( !pb_splits.valid( ) || !golds.valid( ) || !history.valid( ) )
			return;

		// rows without a name or a time are left out, and those past what a chamber keeps.
		auto data      = std::make_unique< impl_t::splits_data_t >( );
		data->m_import = import;

		for( const split_t& split : pb_splits )
			if( split.m_name[ 0 ] && split.m_ticks >= 0 && data->m_pb_splits.size( ) < max_store_splits )
				data->m_pb_splits.push_back( split );

		for( const split_t& gold : golds )
			if( gold.m_name[ 0 ] && gold.m_ticks >= 0 && data->m_golds.size( ) < max_store_splits )
				data->m_golds.push_back( gold );

		for( const pb_t& pb : history )
			if( pb.m_ticks >= 0 && data->m_history.size( ) < max_store_history )
				data->m_history.push_back( pb );

		m_impl->enqueue( impl_t::job_kind_t::splits_import,
		                 [ & ]( impl_t::job_t& job ) { job.m_splits_import = std::move( data ); } );
	}

	void Store::import_attempts( const char* source, const imported_attempt_t* attempts, std::size_t attempt_count,
	                             const split_t* splits, std::size_t split_count ) {
		if( !source || !source[ 0 ] || !opened( ) )
			return;

		if( attempt_count && !attempts )
			return;

		if( split_count && !splits )
			return;

		// the worker gets a copy.
		auto data      = std::make_unique< impl_t::attempts_data_t >( );
		data->m_source = source;
		data->m_attempts.reserve( attempt_count );
		data->m_splits.reserve( split_count );

		for( std::size_t index = 0; index < attempt_count; ++index ) {
			// an attempt without a chamber or a time is left out.
			imported_attempt_t imported = attempts[ index ];
			const attempt_t&   attempt  = imported.m_attempt;
			if( !attempt.m_map[ 0 ] || !attempt.m_category[ 0 ] || attempt.m_ticks < 0 )
				continue;

			// and so is one whose splits aren't all there.
			const std::size_t first = imported.m_first_split;
			if( first + imported.m_split_count > split_count )
				continue;

			// its splits, up to what an attempt keeps, go behind those copied so far.
			imported.m_first_split = static_cast< std::uint32_t >( data->m_splits.size( ) );
			imported.m_split_count = std::min( imported.m_split_count,
			                                   static_cast< std::uint32_t >( max_store_splits ) );
			data->m_splits.insert( data->m_splits.end( ), splits + first, splits + first + imported.m_split_count );
			data->m_attempts.push_back( imported );
		}

		m_impl->enqueue( impl_t::job_kind_t::attempts_import,
		                 [ & ]( impl_t::job_t& job ) { job.m_attempts_import = std::move( data ); } );
	}

	void Store::remove_splits_import( const char* source, const char* category ) {
		if( !source || !source[ 0 ] )
			return;

		m_impl->enqueue( impl_t::job_kind_t::splits_remove,
		                 [ & ]( impl_t::job_t& job ) { job.set_removed_import( source, category ); } );
	}
}

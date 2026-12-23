#include "store_impl.h"

#include "store_schema.h"
#include "text.h"

#include <cstring>
#include <filesystem>
#include <system_error>

// the store as the rest of the client sees it: opening and closing, queueing
// writes for the worker, and reading from the cache.

namespace p2sr {
	using namespace store_database;

	namespace {
		// the pool covers a burst of resets; more jobs are allocated only when
		// the worker is stuck behind a slow disk.
		constexpr std::size_t job_pool_size{ 32 };
		constexpr std::size_t queue_capacity{ 1024 };
	}

	// queue a write; dropped when the store isn't open.
	template < typename fill_t >
	void Store::impl_t::enqueue( job_kind_t kind, const fill_t& fill ) {
		if( !m_opened.load( std::memory_order_acquire ) )
			return;

		{
			const std::lock_guard lock{ m_queue_mutex };

			if( !m_running || m_stop )
				return;

			job_t* job{ };

			if( m_free.empty( ) ) {
				m_jobs.push_back( std::make_unique< job_t >( ) );
				job = m_jobs.back( ).get( );
			}
			else {
				job = m_free.back( );
				m_free.pop_back( );
			}

			job->m_kind = kind;
			fill( *job );
			m_pending.push_back( job );
			++m_queued;
		}

		m_wake.notify_one( );
	}

	// block until every write queued before the call is on disk.
	void Store::impl_t::wait_for_writes( ) {
		std::unique_lock    lock{ m_queue_mutex };
		const std::uint64_t target = m_queued;
		m_done.wait( lock, [ & ] { return m_completed >= target || !m_running; } );
	}

	Store::~Store( ) {
		close( );
	}

	Store::Store( ) : m_impl{ std::make_unique< impl_t >( ) } {
	}

	bool Store::open( const char* folder ) {
		close( );

		if( !folder || !folder[ 0 ] )
			return false;

		// the caller owns the user data folder and creates it; a folder that
		// isn't there is a wrong path, not a place to start a new history.
		std::error_code             error;
		const std::filesystem::path directory = std::filesystem::u8path( folder );
		if( !std::filesystem::is_directory( directory, error ) )
			return false;

		impl_t& impl = *m_impl;
		impl.m_path  = ( directory / store_file_name ).u8string( );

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

	void Store::begin_session( std::int64_t started_at ) {
		m_impl->enqueue( impl_t::job_kind_t::session, [ & ]( impl_t::job_t& job ) { job.m_time = started_at; } );
	}

	void Store::record_attempt( const attempt_t& attempt, const split_t* splits, std::size_t split_count ) {
		// an attempt needs a chamber and a time; splits beyond the record's
		// capacity are dropped rather than the whole attempt.
		if( !attempt.m_map[ 0 ] || !attempt.m_category[ 0 ] || attempt.m_ticks < 0 || ( split_count && !splits ) )
			return;

		// a finished attempt's last split without a time of its own is the
		// finish: no split, but the segment up to it has a gold.
		split_t finish{ };

		if( split_count > 1 && splits[ split_count - 1 ].m_ticks == no_time &&
		    attempt.m_result == attempt_result_t::finished ) {
			finish         = splits[ --split_count ];
			finish.m_ticks = attempt.m_ticks;
		}

		const std::size_t count = std::min( split_count, max_store_splits );
		m_impl->enqueue( impl_t::job_kind_t::attempt, [ & ]( impl_t::job_t& job ) {
			job.m_finish  = count == split_count ? finish : split_t{ };
			job.m_attempt = attempt;
			std::copy( splits, splits + count, job.m_splits.begin( ) );
			job.m_split_count = count;
		} );
	}

	void Store::record_demo( const demo_t& demo ) {
		if( !demo.m_file[ 0 ] )
			return;

		m_impl->enqueue( impl_t::job_kind_t::demo, [ & ]( impl_t::job_t& job ) { job.m_demo = demo; } );
	}

	void Store::forget_demo( const char* file ) {
		if( !file || !file[ 0 ] )
			return;

		m_impl->enqueue( impl_t::job_kind_t::forget_demo, [ & ]( impl_t::job_t& job ) {
			job.m_demo = { };
			copy_text( job.m_demo.m_file, sizeof( job.m_demo.m_file ), file );
		} );
	}

	bool Store::chamber( const char* map, const char* category, chamber_stats_t& stats ) const {
		stats = impl_t::empty_stats( );

		if( !map || !category )
			return false;

		const std::lock_guard    lock{ m_impl->m_cache_mutex };
		const impl_t::chamber_t* chamber = m_impl->find_chamber( map, category );
		if( chamber ) {
			stats = chamber->m_stats;
			stats.m_attempts += chamber->m_import_attempts;
			stats.m_finished += chamber->m_import_finished;
		}

		// the PB is the best of the local one, the board's (the boards'
		// answer of this start or the imported one) and another timer's
		// imported one.
		stats.m_local_pb_ticks = stats.m_pb_ticks;
		stats.m_board_pb_ticks = impl_t::better_time( m_impl->board_pb( map, category ),
		                                              chamber ? chamber->m_board_pb_ticks : no_time );
		stats.m_pb_ticks = impl_t::better_time( impl_t::better_time( stats.m_local_pb_ticks, stats.m_board_pb_ticks ),
		                                        chamber ? chamber->m_import_pb_ticks : no_time );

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
		if( !map || !category || !counts || !capacity )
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
		const std::int32_t local    = chamber->m_stats.m_pb_ticks;
		const bool         imported = chamber->m_import_pb_ticks != no_time &&
		                      ( local == no_time || chamber->m_import_pb_ticks < local );
		const std::vector< split_t >& pb    = imported ? chamber->m_import_pb_splits : chamber->m_pb_splits;
		const std::size_t             count = std::min( capacity, pb.size( ) );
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

		// the local golds in their order, each the faster of it and an
		// imported one of its name; imported names after them.
		std::size_t count = std::min( capacity, chamber->m_golds.size( ) );
		std::copy_n( chamber->m_golds.begin( ), count, splits );
		const std::size_t local = count;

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

	void Store::cache_response( const char* key, const char* body, std::size_t size, std::int64_t fetched_at ) {
		if( !key || !key[ 0 ] || ( size && !body ) )
			return;

		m_impl->enqueue( impl_t::job_kind_t::board, [ & ]( impl_t::job_t& job ) {
			job.m_owner = key;
			job.m_value.assign( body ? body : "", size );
			job.m_time = fetched_at;
		} );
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
		if( !mod_id || !mod_id[ 0 ] || !key || !key[ 0 ] || !opened( ) )
			return;

		// the mod's own map changes right away, so its next mod_get sees the
		// value; the disk catches up on the worker.
		{
			const impl_t::mod_key_t name{ mod_id, key };
			const std::lock_guard   lock{ m_impl->m_mod_mutex };

			if( value )
				m_impl->m_mod_values[ name ] = value;
			else
				m_impl->m_mod_values.erase( name );
		}

		m_impl->enqueue( impl_t::job_kind_t::mod_value, [ & ]( impl_t::job_t& job ) {
			job.m_owner = mod_id;
			job.m_key   = key;
			job.m_value = value ? value : "";
			job.m_erase = !value;
		} );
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

	void Store::set_board_pbs( const char* category, const board_pb_t* pbs, std::size_t count ) {
		if( !category || !category[ 0 ] || ( count && !pbs ) || !opened( ) )
			return;

		// the other categories' times stay; this one's are replaced, each
		// map once at its best time.
		std::vector< impl_t::board_time_t > times;
		{
			const std::lock_guard lock{ m_impl->m_cache_mutex };

			for( const impl_t::board_time_t& time : m_impl->m_board_pbs )
				if( time.m_category != category )
					times.push_back( time );
		}

		for( std::size_t index = 0; index < count; ++index ) {
			const board_pb_t& pb = pbs[ index ];
			if( !pb.m_map[ 0 ] || pb.m_ticks < 0 )
				continue;

			const std::string map = field( pb.m_map, sizeof( pb.m_map ) );
			const auto known = std::find_if( times.begin( ), times.end( ), [ & ]( const impl_t::board_time_t& time ) {
				return time.m_category == category && time.m_map == map;
			} );

			if( known == times.end( ) )
				times.push_back( { category, map, pb.m_ticks } );
			else
				known->m_ticks = std::min( known->m_ticks, pb.m_ticks );
		}

		std::sort( times.begin( ), times.end( ),
		           []( const impl_t::board_time_t& left, const impl_t::board_time_t& right ) {
			           return left.m_category != right.m_category ? left.m_category < right.m_category
			                                                      : left.m_map < right.m_map;
		           } );

		// screens rebuild only when a time changed.
		{
			const std::lock_guard lock{ m_impl->m_cache_mutex };

			const bool same = std::equal( times.begin( ), times.end( ), m_impl->m_board_pbs.begin( ),
			                              m_impl->m_board_pbs.end( ),
			                              []( const impl_t::board_time_t& left, const impl_t::board_time_t& right ) {
				                              return left.m_category == right.m_category && left.m_map == right.m_map &&
				                                     left.m_ticks == right.m_ticks;
			                              } );

			if( same )
				return;

			m_impl->m_board_pbs = std::move( times );
		}

		m_impl->m_revision.fetch_add( 1, std::memory_order_release );
	}

	void Store::import_board( const char* category, const board_pb_t* pbs, std::size_t pb_count, const pb_t* history,
	                          std::size_t history_count, const board_gold_t* golds, std::size_t gold_count ) {
		if( !category || !category[ 0 ] || ( pb_count && !pbs ) || ( history_count && !history ) ||
		    ( gold_count && !golds ) || !opened( ) )
			return;

		// rows without a chamber, a time or a name are left out.
		auto data = std::make_unique< impl_t::import_t >( );

		for( std::size_t index = 0; index < pb_count; ++index ) {
			if( pbs[ index ].m_map[ 0 ] && pbs[ index ].m_ticks >= 0 )
				data->m_pbs.push_back( pbs[ index ] );
		}

		for( std::size_t index = 0; index < history_count; ++index ) {
			if( history[ index ].m_map[ 0 ] && history[ index ].m_ticks >= 0 )
				data->m_history.push_back( history[ index ] );
		}

		for( std::size_t index = 0; index < gold_count; ++index ) {
			if( golds[ index ].m_map[ 0 ] && golds[ index ].m_segment.m_name[ 0 ] &&
			    golds[ index ].m_segment.m_ticks >= 0 )
				data->m_golds.push_back( golds[ index ] );
		}

		m_impl->enqueue( impl_t::job_kind_t::board_import, [ & ]( impl_t::job_t& job ) {
			job.m_owner  = category;
			job.m_import = std::move( data );
		} );
	}

	void Store::import_splits( const splits_import_t& import, const split_t* pb_splits, std::size_t pb_count,
	                           const split_t* golds, std::size_t gold_count, const pb_t* history,
	                           std::size_t history_count ) {
		if( !import.m_source[ 0 ] || !import.m_map[ 0 ] || !import.m_category[ 0 ] || ( pb_count && !pb_splits ) ||
		    ( gold_count && !golds ) || ( history_count && !history ) || !opened( ) )
			return;

		// rows without a name or a time are left out, and splits past what a chamber keeps.
		auto data      = std::make_unique< impl_t::splits_data_t >( );
		data->m_import = import;

		for( std::size_t index = 0; index < pb_count && data->m_pb_splits.size( ) < max_store_splits; ++index ) {
			if( pb_splits[ index ].m_name[ 0 ] && pb_splits[ index ].m_ticks >= 0 )
				data->m_pb_splits.push_back( pb_splits[ index ] );
		}

		for( std::size_t index = 0; index < gold_count && data->m_golds.size( ) < max_store_splits; ++index ) {
			if( golds[ index ].m_name[ 0 ] && golds[ index ].m_ticks >= 0 )
				data->m_golds.push_back( golds[ index ] );
		}

		for( std::size_t index = 0; index < history_count && data->m_history.size( ) < max_store_history; ++index ) {
			if( history[ index ].m_ticks >= 0 )
				data->m_history.push_back( history[ index ] );
		}

		m_impl->enqueue( impl_t::job_kind_t::splits_import,
		                 [ & ]( impl_t::job_t& job ) { job.m_splits_import = std::move( data ); } );
	}

	void Store::import_attempts( const char* source, const imported_attempt_t* attempts, std::size_t attempt_count,
	                             const split_t* splits, std::size_t split_count ) {
		if( !source || !source[ 0 ] || ( attempt_count && !attempts ) || ( split_count && !splits ) || !opened( ) )
			return;

		// attempts without a chamber or a time, or whose splits aren't all
		// there, are left out, and splits past what an attempt keeps.
		auto data      = std::make_unique< impl_t::attempts_data_t >( );
		data->m_source = source;
		data->m_attempts.reserve( attempt_count );
		data->m_splits.reserve( split_count );

		for( std::size_t index = 0; index < attempt_count; ++index ) {
			imported_attempt_t attempt = attempts[ index ];
			if( !attempt.m_attempt.m_map[ 0 ] || !attempt.m_attempt.m_category[ 0 ] || attempt.m_attempt.m_ticks < 0 ||
			    static_cast< std::size_t >( attempt.m_first_split ) + attempt.m_split_count > split_count )
				continue;

			const std::uint32_t first = attempt.m_first_split;
			attempt.m_first_split     = static_cast< std::uint32_t >( data->m_splits.size( ) );
			attempt.m_split_count     = std::min< std::uint32_t >( attempt.m_split_count,
			                                                       static_cast< std::uint32_t >( max_store_splits ) );
			data->m_splits.insert( data->m_splits.end( ), splits + first, splits + first + attempt.m_split_count );
			data->m_attempts.push_back( attempt );
		}

		m_impl->enqueue( impl_t::job_kind_t::attempts_import,
		                 [ & ]( impl_t::job_t& job ) { job.m_attempts_import = std::move( data ); } );
	}

	void Store::remove_splits_import( const char* source, const char* category ) {
		if( !source || !source[ 0 ] )
			return;

		m_impl->enqueue( impl_t::job_kind_t::splits_remove, [ & ]( impl_t::job_t& job ) {
			job.m_owner = source;
			job.m_key   = category ? category : "";
		} );
	}
}

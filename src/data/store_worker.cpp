#include "store_impl.h"

#include "checkpoints.h"
#include "clock.h"
#include "store_schema.h"
#include "text.h"

// the store's worker thread: opening the database, taking the queue batch by
// batch, and writing what the player's own play brings, on disk first and then
// in the cache.

namespace p2sr {
	using namespace store_database;

	void Store::impl_t::run( ) {
		const bool ready = start_database( );
		{
			const std::lock_guard lock{ m_queue_mutex };
			m_started = true;
			m_running = ready;
		}

		m_done.notify_all( );

		if( !ready ) {
			close_database( );
			return;
		}

		for( ;; ) {
			{
				std::unique_lock lock{ m_queue_mutex };
				m_wake.wait( lock, [ this ] { return m_stop || !m_pending.empty( ); } );

				if( m_pending.empty( ) )
					break;

				m_batch.swap( m_pending );
			}

			write_batch( );

			{
				const std::lock_guard lock{ m_queue_mutex };
				m_completed += m_batch.size( );

				for( job_t* job : m_batch ) {
					job->m_import.reset( );
					job->m_splits_import.reset( );
					job->m_attempts_import.reset( );
					m_free.push_back( job );
				}

				m_batch.clear( );
			}

			m_done.notify_all( );
		}

		{
			const std::lock_guard lock{ m_queue_mutex };
			m_running = false;
		}

		m_done.notify_all( );
		close_database( );
	}

	bool Store::impl_t::start_database( ) {
		for( int attempt = 0; attempt < 2; ++attempt ) {
			const open_result_t result = open_database( m_path, store_schema_version, m_database );
			int                 error  = SQLITE_OK;

			if( result == open_result_t::opened ) {
				error = load_cache( );
				if( error == SQLITE_OK ) {
					prune_board_cache( );
					open_reader( );

					return true;
				}

				close_database( );
			}

			const bool corrupt = result == open_result_t::corrupt ||
			                     ( result == open_result_t::opened && corrupt_code( error ) );

			const std::string moved_to = corrupt && attempt == 0 ? move_database_aside( m_path ) : std::string{ };
			if( moved_to.empty( ) )
				return false;

			record_recovery( moved_to );
		}

		return false;
	}

	void Store::impl_t::open_reader( ) {
		sqlite3* reader{ };
		if( sqlite3_open_v2( m_path.c_str( ), &reader, SQLITE_OPEN_READWRITE, nullptr ) != SQLITE_OK ) {
			sqlite3_close_v2( reader );
			return;
		}

		sqlite3_busy_timeout( reader, busy_timeout_ms );
		const std::lock_guard lock{ m_reader_mutex };
		m_reader = reader;
	}

	void Store::impl_t::close_database( ) {
		{
			const std::lock_guard lock{ m_reader_mutex };
			sqlite3_close_v2( m_reader );
			m_reader = nullptr;
		}

		// the last connection to close checkpoints the WAL into the file.
		sqlite3_close_v2( m_database );
		m_database = nullptr;
	}

	void Store::impl_t::prune_board_cache( ) {
		Statement prune{ m_database, "delete from board_cache where fetched_at < ?" };
		prune.bind( 1, unix_time( ) - board_cache_max_age );
		prune.run( );
	}

	void Store::impl_t::write_batch( ) {
		const bool transaction = exec( m_database, "begin immediate" ) == SQLITE_OK;

		for( const job_t* job : m_batch ) {
			// a job that fails is rolled back alone; the others still land.
			exec( m_database, "savepoint job" );

			if( write( *job ) )
				exec( m_database, "release job" );
			else
				exec( m_database, "rollback to job; release job" );
		}

		if( transaction && exec( m_database, "commit" ) != SQLITE_OK ) {
			exec( m_database, "rollback" );
			load_cache( );
		}

		m_revision.fetch_add( 1, std::memory_order_release );
	}

	bool Store::impl_t::write( const job_t& job ) {
		switch( job.m_kind ) {
		case job_kind_t::session:
			return write_session( job );
		case job_kind_t::attempt:
			return write_attempt( job );
		case job_kind_t::demo:
			return write_demo( job );
		case job_kind_t::forget_demo:
			return write_forget_demo( job );
		case job_kind_t::board:
			return write_board( job );
		case job_kind_t::mod_value:
			return write_mod_value( job );
		case job_kind_t::board_import:
			return write_import( job );
		case job_kind_t::splits_import:
			return write_splits_import( job );
		case job_kind_t::splits_remove:
			return write_splits_remove( job );
		case job_kind_t::attempts_import:
			return write_attempts_import( job );
		default:
			return false;
		}
	}

	bool Store::impl_t::write_session( const job_t& job ) {
		Statement insert{ m_database, "insert into sessions ( started_at ) values ( ? )" };
		insert.bind( 1, job.m_time );

		if( insert.run( ) != SQLITE_OK )
			return false;

		m_session_id    = sqlite3_last_insert_rowid( m_database );
		m_session_ticks = 0;

		const std::lock_guard lock{ m_cache_mutex };
		m_cache.m_session    = { job.m_time, 0, 0, 0 };
		m_cache.m_in_session = true;

		for( chamber_t& chamber : m_cache.m_chambers ) {
			chamber.m_stats.m_session_attempts   = 0;
			chamber.m_stats.m_session_best_ticks = no_time;
		}

		return true;
	}

	bool Store::impl_t::write_attempt( const job_t& job ) {
		const attempt_t&  attempt = job.m_attempt;
		written_attempt_t written{ };
		written.m_map      = field( attempt.m_map, sizeof( attempt.m_map ) );
		written.m_category = field( attempt.m_category, sizeof( attempt.m_category ) );

		if( !insert_attempt( job, written ) )
			return false;

		Statement split{ m_database, insert_split_sql };
		if( !insert_splits( split, written.m_id, job.m_splits.data( ), job.m_split_count ) )
			return false;

		// practice mode allows anything (noclip, savestates), so its times
		// never become a PB, a gold, a session best or a history bar.
		const chamber_t*   chamber     = find_chamber( written.m_map.c_str( ), written.m_category.c_str( ) );
		const std::int32_t previous_pb = chamber ? chamber->m_stats.m_pb_ticks : no_time;
		written.m_previous_pb          = previous_pb;
		written.m_set_at               = attempt.m_started_at + attempt.m_ticks / store_ticks_per_second;

		written.m_pb = attempt.m_result == attempt_result_t::finished && !attempt.m_practice &&
		               ( previous_pb == no_time || attempt.m_ticks < previous_pb );
		if( written.m_pb && !write_pb( written, attempt.m_ticks ) )
			return false;

		if( !attempt.m_practice ) {
			if( chamber )
				written.m_golds = chamber->m_golds;

			if( !update_golds( job, written ) )
				return false;
		}

		if( m_session_id )
			m_session_ticks += attempt.m_ticks;

		cache_attempt( job, written );

		return true;
	}

	bool Store::impl_t::insert_attempt( const job_t& job, written_attempt_t& written ) {
		const attempt_t& attempt = job.m_attempt;
		Statement        insert{
            m_database,
            "insert into attempts ( session_id, map, category, result, ticks, started_at, coop, practice, demo ) "
		           "values ( ?, ?, ?, ?, ?, ?, ?, ?, ? )" };

		if( m_session_id )
			insert.bind( 1, m_session_id );
		else
			insert.bind_null( 1 );

		insert.bind( 2, written.m_map );
		insert.bind( 3, written.m_category );
		insert.bind( 4, static_cast< std::int64_t >( attempt.m_result ) );
		insert.bind( 5, static_cast< std::int64_t >( attempt.m_ticks ) );
		insert.bind( 6, attempt.m_started_at );
		insert.bind( 7, static_cast< std::int64_t >( attempt.m_coop ) );
		insert.bind( 8, static_cast< std::int64_t >( attempt.m_practice ) );
		insert.bind( 9, field( attempt.m_demo, sizeof( attempt.m_demo ) ) );

		if( insert.run( ) != SQLITE_OK )
			return false;

		written.m_id = sqlite3_last_insert_rowid( m_database );
		return true;
	}

	bool Store::impl_t::insert_splits( Statement& insert, std::int64_t attempt_id, const split_t* splits,
	                                   std::size_t count ) {
		for( std::size_t index = 0; index < count; ++index ) {
			insert.bind( 1, attempt_id );
			insert.bind( 2, static_cast< std::int64_t >( index ) );
			insert.bind( 3, field( splits[ index ].m_name, sizeof( splits[ index ].m_name ) ) );
			insert.bind( 4, static_cast< std::int64_t >( splits[ index ].m_ticks ) );

			if( insert.run( ) != SQLITE_OK )
				return false;
		}

		return true;
	}

	bool Store::impl_t::write_pb( const written_attempt_t& written, std::int32_t ticks ) {
		Statement pb{
		    m_database,
		    "insert into pbs ( map, category, attempt_id, ticks, set_at ) values ( ?, ?, ?, ?, ? ) on conflict ( "
		    "map, category ) "
		    "do update set attempt_id = excluded.attempt_id, ticks = excluded.ticks, set_at = excluded.set_at" };
		pb.bind( 1, written.m_map );
		pb.bind( 2, written.m_category );
		pb.bind( 3, written.m_id );
		pb.bind( 4, static_cast< std::int64_t >( ticks ) );
		pb.bind( 5, written.m_set_at );

		if( pb.run( ) != SQLITE_OK )
			return false;

		Statement history{ m_database, "insert into pb_history ( map, category, ticks, previous_ticks, set_at, "
		                               "session_id ) values ( ?, ?, ?, ?, ?, ? )" };
		history.bind( 1, written.m_map );
		history.bind( 2, written.m_category );
		history.bind( 3, static_cast< std::int64_t >( ticks ) );
		history.bind( 4, static_cast< std::int64_t >( written.m_previous_pb ) );
		history.bind( 5, written.m_set_at );

		if( m_session_id )
			history.bind( 6, m_session_id );
		else
			history.bind_null( 6 );

		return history.run( ) == SQLITE_OK;
	}

	// golds are the best segment per split name, from any run-mode
	// attempt that reached the split, finished or not.
	bool Store::impl_t::update_golds( const job_t& job, written_attempt_t& written ) {
		std::vector< split_t >& golds = written.m_golds;

		// a gold this run beat is the player's own from now on, also one
		// that came from the boards.
		Statement upsert{ m_database,
		                  "insert into golds ( map, category, name, position, ticks ) values ( ?, ?, ?, ?, ? ) "
		                  "on conflict ( map, category, name ) do update set ticks = excluded.ticks, source = 0" };

		std::array< split_t, max_run_segments > segments{ };

		const std::size_t count = run_segments( job.m_splits.data( ), job.m_split_count, job.m_finish, segments.data( ),
		                                        segments.size( ) );
		for( std::size_t index = 0; index < count; ++index ) {
			const std::int32_t segment = segments[ index ].m_ticks;
			const std::string  name    = field( segments[ index ].m_name, sizeof( segments[ index ].m_name ) );

			auto gold = std::find_if( golds.begin( ), golds.end( ),
			                          [ & ]( const split_t& existing ) { return name == existing.m_name; } );
			if( gold != golds.end( ) && gold->m_ticks <= segment )
				continue;

			if( gold == golds.end( ) ) {
				if( golds.size( ) >= max_store_splits )
					continue;

				split_t added{ };
				copy_text( added.m_name, sizeof( added.m_name ), name );
				golds.push_back( added );
				gold = golds.end( ) - 1;
			}

			gold->m_ticks = segment;
			upsert.bind( 1, written.m_map );
			upsert.bind( 2, written.m_category );
			upsert.bind( 3, name );
			upsert.bind( 4, static_cast< std::int64_t >( gold - golds.begin( ) ) );
			upsert.bind( 5, static_cast< std::int64_t >( segment ) );

			if( upsert.run( ) != SQLITE_OK )
				return false;

			written.m_golds_changed = true;
		}

		return true;
	}

	void Store::impl_t::cache_attempt( const job_t& job, written_attempt_t& written ) {
		const attempt_t& attempt  = job.m_attempt;
		const bool       finished = attempt.m_result == attempt_result_t::finished;
		const bool       timed    = !attempt.m_practice;

		const std::lock_guard lock{ m_cache_mutex };
		chamber_t&            entry = add_chamber( m_cache, written.m_map, written.m_category );
		chamber_stats_t&      stats = entry.m_stats;
		++stats.m_attempts;

		if( finished )
			++stats.m_finished;

		stats.m_last_attempt_at = std::max( stats.m_last_attempt_at, attempt.m_started_at );

		if( m_session_id ) {
			++stats.m_session_attempts;
			++m_cache.m_session.m_attempts;
			m_cache.m_session.m_play_seconds = m_session_ticks / store_ticks_per_second;
		}

		if( finished && timed ) {
			entry.m_history.push_back( attempt.m_ticks );

			if( entry.m_history.size( ) > max_store_history )
				entry.m_history.erase( entry.m_history.begin( ) );

			if( m_session_id &&
			    ( stats.m_session_best_ticks == no_time || attempt.m_ticks < stats.m_session_best_ticks ) )
				stats.m_session_best_ticks = attempt.m_ticks;
		}

		if( written.m_pb )
			cache_pb( job, written, entry );

		if( !finished )
			count_reset( entry, job.m_split_count, 1 );

		if( written.m_golds_changed )
			entry.m_golds = std::move( written.m_golds );
	}

	// under the cache lock.
	void Store::impl_t::cache_pb( const job_t& job, const written_attempt_t& written, chamber_t& chamber ) {
		chamber.m_stats.m_pb_ticks = job.m_attempt.m_ticks;
		chamber.m_pb_splits.assign( job.m_splits.begin( ),
		                            job.m_splits.begin( ) + static_cast< std::ptrdiff_t >( job.m_split_count ) );

		pb_t record{ };
		copy_text( record.m_map, sizeof( record.m_map ), written.m_map );
		copy_text( record.m_category, sizeof( record.m_category ), written.m_category );
		record.m_ticks          = job.m_attempt.m_ticks;
		record.m_previous_ticks = written.m_previous_pb;
		record.m_set_at         = written.m_set_at;

		for( std::vector< pb_t >* list : { &m_cache.m_recent_pbs, &chamber.m_pbs } ) {
			list->insert( list->begin( ), record );

			if( list->size( ) > max_store_history )
				list->pop_back( );
		}

		if( m_session_id )
			++m_cache.m_session.m_pbs;
	}

	bool Store::impl_t::write_demo( const job_t& job ) {
		const demo_t&     demo = job.m_demo;
		const std::string file = field( demo.m_file, sizeof( demo.m_file ) );
		Statement         upsert{
            m_database,
            "insert into demos ( file, map, ticks, recorded_at, pb ) values ( ?, ?, ?, ?, ? ) on conflict ( file ) "
		            "do update set map = excluded.map, ticks = excluded.ticks, recorded_at = excluded.recorded_at, "
		            "pb = "
		            "excluded.pb" };
		upsert.bind( 1, file );
		upsert.bind( 2, field( demo.m_map, sizeof( demo.m_map ) ) );
		upsert.bind( 3, static_cast< std::int64_t >( demo.m_ticks ) );
		upsert.bind( 4, demo.m_recorded_at );
		upsert.bind( 5, static_cast< std::int64_t >( demo.m_pb ) );

		if( upsert.run( ) != SQLITE_OK )
			return false;

		const std::lock_guard lock{ m_cache_mutex };
		erase_demo( file );
		demo_t stored = demo;
		copy_text( stored.m_file, sizeof( stored.m_file ), file );
		copy_text( stored.m_map, sizeof( stored.m_map ), field( demo.m_map, sizeof( demo.m_map ) ) );

		// newest first; among equal times the latest recorded comes first.
		const auto position =
		    std::find_if( m_cache.m_demos.begin( ), m_cache.m_demos.end( ),
		                  [ & ]( const demo_t& existing ) { return existing.m_recorded_at <= stored.m_recorded_at; } );
		m_cache.m_demos.insert( position, stored );

		return true;
	}

	bool Store::impl_t::write_forget_demo( const job_t& job ) {
		const std::string file = field( job.m_demo.m_file, sizeof( job.m_demo.m_file ) );
		Statement         remove{ m_database, "delete from demos where file = ?" };
		remove.bind( 1, file );

		if( remove.run( ) != SQLITE_OK )
			return false;

		const std::lock_guard lock{ m_cache_mutex };
		erase_demo( file );

		return true;
	}

	void Store::impl_t::erase_demo( const std::string& file ) {
		m_cache.m_demos.erase( std::remove_if( m_cache.m_demos.begin( ), m_cache.m_demos.end( ),
		                                       [ & ]( const demo_t& demo ) { return file == demo.m_file; } ),
		                       m_cache.m_demos.end( ) );
	}

	bool Store::impl_t::write_board( const job_t& job ) {
		Statement upsert{ m_database,
		                  "insert into board_cache ( key, body, fetched_at ) values ( ?, ?, ? ) "
		                  "on conflict ( key ) do update set body = excluded.body, fetched_at = excluded.fetched_at" };
		upsert.bind( 1, job.m_owner );
		upsert.bind_blob( 2, job.m_value );
		upsert.bind( 3, job.m_time );

		return upsert.run( ) == SQLITE_OK;
	}

	bool Store::impl_t::write_mod_value( const job_t& job ) {
		if( job.m_erase ) {
			Statement remove{ m_database, "delete from mod_values where mod_id = ? and key = ?" };
			remove.bind( 1, job.m_owner );
			remove.bind( 2, job.m_key );

			return remove.run( ) == SQLITE_OK;
		}

		Statement upsert{ m_database, "insert into mod_values ( mod_id, key, value ) values ( ?, ?, ? ) on "
		                              "conflict ( mod_id, key ) do update set value = excluded.value" };
		upsert.bind( 1, job.m_owner );
		upsert.bind( 2, job.m_key );
		upsert.bind( 3, job.m_value );

		return upsert.run( ) == SQLITE_OK;
	}
}

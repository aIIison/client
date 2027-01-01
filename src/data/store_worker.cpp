#include "store_impl.h"

#include "checkpoints.h"
#include "clock.h"
#include "store_schema.h"
#include "text.h"

#include <array>

// the store's worker thread: opening the database, taking the queue batch by batch, and writing what the
// player's own play brings, on disk first and then in the cache.

namespace p2sr {
	using store_database::busy_timeout_ms;
	using store_database::corrupt_code;
	using store_database::exec;
	using store_database::field;
	using store_database::move_database_aside;
	using store_database::open_database;
	using store_database::open_result_t;
	using store_database::record_recovery;
	using store_database::Statement;

	void Store::impl_t::run( ) {
		// open the database, and tell Store::open how that went.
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
			// take everything that is queued; when told to stop, only once nothing is left.
			{
				std::unique_lock lock{ m_queue_mutex };
				m_wake.wait( lock, [ this ] { return m_stop || !m_pending.empty( ); } );

				if( m_pending.empty( ) )
					break;

				m_batch.swap( m_pending );
			}

			write_batch( );

			// the jobs go back to the pool, without the large data of an import.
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

		// nobody has to wait for us any more.
		{
			const std::lock_guard lock{ m_queue_mutex };
			m_running = false;
		}

		m_done.notify_all( );
		close_database( );
	}

	// opens the database and fills the cache. a corrupt file is moved aside, and a fresh one tried once.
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

			// the damage may only show while reading.
			const bool corrupt = result == open_result_t::corrupt || corrupt_code( error );
			if( !corrupt || attempt > 0 )
				return false;

			const std::string moved_to = move_database_aside( m_path );
			if( moved_to.empty( ) )
				return false;

			record_recovery( moved_to );
		}

		return false;
	}

	// the second connection, for cached_response. without it that only finds nothing.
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

	// drops the board responses that are too old to be of use.
	void Store::impl_t::prune_board_cache( ) {
		Statement prune{ m_database, "delete from board_cache where fetched_at < ?" };
		prune.bind( 1, unix_time( ) - board_cache_max_age );
		prune.run( );
	}

	// -- taking the queue --

	// writes the whole batch in one transaction.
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

		// nothing landed: the cache goes back to what the disk has.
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
		case job_kind_t::forget_run:
			return write_forget_run( job );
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

	// -- sessions and attempts --

	bool Store::impl_t::write_session( const job_t& job ) {
		Statement insert{ m_database, "insert into sessions ( started_at ) values ( ? )" };
		insert.bind( 1, job.m_time );

		if( insert.run( ) != SQLITE_OK )
			return false;

		m_session_id    = sqlite3_last_insert_rowid( m_database );
		m_session_ticks = 0;

		// in the cache every session number starts over.
		const std::lock_guard lock{ m_cache_mutex };
		m_cache.m_session              = { };
		m_cache.m_session.m_started_at = job.m_time;
		m_cache.m_in_session           = true;

		for( chamber_t& chamber : m_cache.m_chambers ) {
			chamber.m_stats.m_session_attempts   = 0;
			chamber.m_stats.m_session_best_ticks = no_time;
		}

		return true;
	}

	bool Store::impl_t::write_attempt( const job_t& job ) {
		// the attempt, then its splits.
		const attempt_t&  attempt = job.m_attempt;
		written_attempt_t written{ };
		written.m_map        = field( attempt.m_map );
		written.m_category   = field( attempt.m_category );
		written.m_session_id = m_session_id;

		if( !insert_attempt( job, written ) )
			return false;

		Statement split{ m_database, insert_split_sql };
		if( !insert_splits( split, written.m_id, job.m_splits.data( ), job.m_splits.size( ) ) )
			return false;

		// what it has to beat.
		written.m_previous_pb = no_time;
		if( const chamber_t* chamber = find_chamber( written.m_map.c_str( ), written.m_category.c_str( ) ) ) {
			written.m_previous_pb = chamber->m_stats.m_pb_ticks;
			written.m_golds       = chamber->m_golds;
		}

		if( !write_bests( job, written ) )
			return false;

		// it is on disk: now the cache.
		if( m_session_id )
			m_session_ticks += attempt.m_ticks;

		cache_attempt( job, written );

		return true;
	}

	bool Store::impl_t::insert_attempt( const job_t& job, written_attempt_t& written ) {
		const attempt_t& attempt = job.m_attempt;

		// the practice column says why it doesn't count: 1 practice, 2 a reconnect. only a 0 counts.
		const int reconnected = attempt.m_reconnected ? 2 : 0;
		const int not_counted = attempt.m_practice ? 1 : reconnected;

		Statement insert{
		    m_database,
		    "insert into attempts ( session_id, map, category, result, ticks, started_at, coop, practice, demo ) "
		    "values ( ?, ?, ?, ?, ?, ?, ?, ?, ? )" };

		// an attempt outside a session has none.
		if( m_session_id )
			insert.bind( 1, m_session_id );
		else
			insert.bind_null( 1 );

		insert.bind( 2, written.m_map );
		insert.bind( 3, written.m_category );
		insert.bind( 4, static_cast< std::int64_t >( attempt.m_result ) );
		insert.bind( 5, attempt.m_ticks );
		insert.bind( 6, attempt.m_started_at );
		insert.bind( 7, attempt.m_coop );
		insert.bind( 8, not_counted );
		insert.bind( 9, field( attempt.m_demo ) );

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
			insert.bind( 3, field( splits[ index ].m_name ) );
			insert.bind( 4, splits[ index ].m_ticks );

			if( insert.run( ) != SQLITE_OK )
				return false;
		}

		return true;
	}

	// the PB and the golds of an attempt that is on disk, new or read back after another one was deleted.
	bool Store::impl_t::write_bests( const job_t& job, written_attempt_t& written ) {
		// practice mode allows anything (noclip, savestates), so its times never become a PB, a gold, a session best or
		// a history bar. nor does an online run with a reconnect, until somebody decides that it counts.
		const attempt_t& attempt = job.m_attempt;
		if( attempt.m_practice || attempt.m_reconnected )
			return true;

		// is it a PB?
		written.m_set_at    = attempt.m_started_at + attempt.m_ticks / store_ticks_per_second;
		const bool finished = attempt.m_result == attempt_result_t::finished;
		written.m_pb        = finished && beats( attempt.m_ticks, written.m_previous_pb );

		if( written.m_pb && !write_pb( written, attempt.m_ticks ) )
			return false;

		// a reset attempt can have a gold too.
		return update_golds( job, written );
	}

	bool Store::impl_t::write_pb( const written_attempt_t& written, std::int32_t ticks ) {
		// the chamber's PB points at this attempt.
		Statement pb{
		    m_database,
		    "insert into pbs ( map, category, attempt_id, ticks, set_at ) values ( ?, ?, ?, ?, ? ) on conflict ( "
		    "map, category ) "
		    "do update set attempt_id = excluded.attempt_id, ticks = excluded.ticks, set_at = excluded.set_at" };
		pb.bind( 1, written.m_map );
		pb.bind( 2, written.m_category );
		pb.bind( 3, written.m_id );
		pb.bind( 4, ticks );
		pb.bind( 5, written.m_set_at );

		if( pb.run( ) != SQLITE_OK )
			return false;

		// and the PB history gets a row.
		Statement history{ m_database, "insert into pb_history ( map, category, ticks, previous_ticks, set_at, "
		                               "session_id ) values ( ?, ?, ?, ?, ?, ? )" };
		history.bind( 1, written.m_map );
		history.bind( 2, written.m_category );
		history.bind( 3, ticks );
		history.bind( 4, written.m_previous_pb );
		history.bind( 5, written.m_set_at );

		if( written.m_session_id )
			history.bind( 6, written.m_session_id );
		else
			history.bind_null( 6 );

		return history.run( ) == SQLITE_OK;
	}

	// golds are the best segment per split name, from any run-mode attempt that reached the split, finished or
	// not.
	bool Store::impl_t::update_golds( const job_t& job, written_attempt_t& written ) {
		std::vector< split_t >& golds = written.m_golds;

		// a gold this run beat is the player's own from now on, also one that came from the boards. a new name goes
		// after the chamber's other golds.
		Statement upsert{ m_database,
		                  "insert into golds ( map, category, name, position, ticks ) values ( ?1, ?2, ?3, "
		                  "coalesce( ( select max( position ) + 1 from golds where map = ?1 and category = ?2 ), 0 ), ?4 ) "
		                  "on conflict ( map, category, name ) do update set ticks = excluded.ticks, source = 0" };

		std::array< split_t, max_run_segments > segments{ };

		const std::size_t count = run_segments( job.m_splits.data( ), job.m_splits.size( ), job.m_finish,
		                                        segments.data( ), segments.size( ) );
		for( std::size_t index = 0; index < count; ++index ) {
			const std::int32_t segment = segments[ index ].m_ticks;
			const std::string  name    = field( segments[ index ].m_name );

			// is there a gold with this name, as fast or faster?
			auto gold = std::find_if( golds.begin( ), golds.end( ),
			                          [ & ]( const split_t& existing ) { return name == existing.m_name; } );
			if( gold != golds.end( ) && gold->m_ticks <= segment )
				continue;

			// a new name goes at the end.
			if( gold == golds.end( ) ) {
				if( golds.size( ) >= max_store_splits )
					continue;

				split_t added{ };
				copy_text( added.m_name, name );
				golds.push_back( added );
				gold = golds.end( ) - 1;
			}

			gold->m_ticks = segment;

			upsert.bind( 1, written.m_map );
			upsert.bind( 2, written.m_category );
			upsert.bind( 3, name );
			upsert.bind( 4, segment );

			if( upsert.run( ) != SQLITE_OK )
				return false;

			written.m_golds_changed = true;
		}

		return true;
	}

	// what a written attempt changes in the cache.
	void Store::impl_t::cache_attempt( const job_t& job, written_attempt_t& written ) {
		const attempt_t& attempt  = job.m_attempt;
		const bool       finished = attempt.m_result == attempt_result_t::finished;
		const bool       counts   = !attempt.m_practice && !attempt.m_reconnected;

		const std::lock_guard lock{ m_cache_mutex };
		chamber_t&            entry = add_chamber( m_cache, written.m_map, written.m_category );
		chamber_stats_t&      stats = entry.m_stats;

		// the chamber's counts.
		++stats.m_attempts;

		if( finished )
			++stats.m_finished;

		stats.m_last_attempt_at = std::max( stats.m_last_attempt_at, attempt.m_started_at );

		// this session's.
		if( m_session_id ) {
			++stats.m_session_attempts;
			++m_cache.m_session.m_attempts;
			m_cache.m_session.m_play_seconds = m_session_ticks / store_ticks_per_second;
		}

		// a time that counts goes into the history, and may be the session's best.
		if( finished && counts ) {
			entry.m_history.push_back( attempt.m_ticks );

			if( entry.m_history.size( ) > max_store_history )
				entry.m_history.erase( entry.m_history.begin( ) );

			if( m_session_id && beats( attempt.m_ticks, stats.m_session_best_ticks ) )
				stats.m_session_best_ticks = attempt.m_ticks;
		}

		// one with a reconnect is only listed.
		if( finished && !attempt.m_practice )
			cache_run( job, written, entry );

		if( written.m_pb )
			cache_pb( job, written, entry );

		if( !finished )
			count_reset( entry, job.m_splits.size( ), 1 );

		if( written.m_golds_changed )
			entry.m_golds = std::move( written.m_golds );
	}

	// under the cache lock: it goes behind the runs that are as fast.
	void Store::impl_t::cache_run( const job_t& job, const written_attempt_t& written, chamber_t& chamber ) {
		std::vector< run_t >& runs = chamber.m_runs;

		// a new PB takes the mark.
		if( written.m_pb )
			for( run_t& run : runs )
				run.m_pb = false;

		run_t added{ };
		added.m_id          = written.m_id;
		added.m_ticks       = job.m_attempt.m_ticks;
		added.m_started_at  = job.m_attempt.m_started_at;
		added.m_pb          = written.m_pb;
		added.m_reconnected = job.m_attempt.m_reconnected;

		const auto slower = std::find_if( runs.begin( ), runs.end( ),
		                                  [ & ]( const run_t& run ) { return run.m_ticks > added.m_ticks; } );
		runs.insert( slower, added );

		if( runs.size( ) > max_store_history )
			runs.pop_back( );
	}

	// under the cache lock.
	void Store::impl_t::cache_pb( const job_t& job, const written_attempt_t& written, chamber_t& chamber ) {
		chamber.m_stats.m_pb_ticks = job.m_attempt.m_ticks;
		chamber.m_pb_splits        = job.m_splits;

		// it leads both lists of PBs.
		pb_t record{ };
		copy_text( record.m_map, written.m_map );
		copy_text( record.m_category, written.m_category );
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

	// -- demos, board responses and mods --

	bool Store::impl_t::write_demo( const job_t& job ) {
		const demo_t&     demo = job.m_demo;
		const std::string file = field( demo.m_file );
		Statement         upsert{
            m_database,
            "insert into demos ( file, map, ticks, recorded_at, pb ) values ( ?, ?, ?, ?, ? ) on conflict ( file ) "
		            "do update set map = excluded.map, ticks = excluded.ticks, recorded_at = excluded.recorded_at, "
		            "pb = "
		            "excluded.pb" };
		upsert.bind( 1, file );
		upsert.bind( 2, field( demo.m_map ) );
		upsert.bind( 3, demo.m_ticks );
		upsert.bind( 4, demo.m_recorded_at );
		upsert.bind( 5, demo.m_pb );

		if( upsert.run( ) != SQLITE_OK )
			return false;

		const std::lock_guard lock{ m_cache_mutex };
		erase_demo( file );

		// the cache holds it once, in clean fields.
		demo_t stored = demo;
		copy_text( stored.m_file, file );
		copy_text( stored.m_map, field( demo.m_map ) );

		// newest first; among equal times the latest recorded comes first.
		const auto position =
		    std::find_if( m_cache.m_demos.begin( ), m_cache.m_demos.end( ),
		                  [ & ]( const demo_t& existing ) { return existing.m_recorded_at <= stored.m_recorded_at; } );
		m_cache.m_demos.insert( position, stored );

		return true;
	}

	bool Store::impl_t::write_forget_demo( const job_t& job ) {
		const std::string file = field( job.m_demo.m_file );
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
		// no value: the key goes.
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

#include "store_impl.h"

#include "checkpoints.h"
#include "text.h"

#include <array>
#include <limits>

// deleting one of the player's own runs. what it had set is worked out again from the attempts that are left, by the
// code that writes a new attempt's PB and golds.

namespace p2sr {
	using store_database::field;
	using store_database::Statement;

	namespace {
		// a gold that waits for the best segment of the attempts left: slower than any.
		constexpr std::int32_t open_gold{ ( std::numeric_limits< std::int32_t >::max )( ) };

		void bind_chamber( Statement& statement, const std::string& map, const std::string& category ) {
			statement.bind( 1, map );
			statement.bind( 2, category );
		}
	}

	bool Store::impl_t::write_forget_run( const job_t& job ) {
		job_t             run{ };
		written_attempt_t written{ };
		if( !find_run( job.m_run, run, written ) )
			return false;

		const std::string finish = finish_name( written, run );
		copy_text( run.m_finish.m_name, finish );

		if( !reopen_golds( written, run ) || !delete_run( written ) )
			return false;

		if( !write_bests_again( written, finish ) )
			return false;

		// deleting is rare, so everything but the mods' values is read again.
		return load_records( ) == SQLITE_OK;
	}

	// false when it is gone, also when another run has its id by now, and for one that isn't finished, was practice or came
	// from another timer.
	bool Store::impl_t::find_run( const run_t& listed, job_t& run, written_attempt_t& written ) {
		Statement row{ m_database, "select id, session_id, result, ticks, started_at, map, category from attempts "
		                           "where id = ? and ticks = ? and started_at = ? and result = 0 and practice <> 1 "
		                           "and source = ''" };
		row.bind( 1, listed.m_id );
		row.bind( 2, listed.m_ticks );
		row.bind( 3, listed.m_started_at );

		if( !row.next( ) )
			return false;

		written.m_map      = row.text( 5 );
		written.m_category = row.text( 6 );

		return read_attempt( row, run, written );
	}

	// an attempt with its splits, as record_attempt gave it to the worker. the row starts with its id, session_id, result,
	// ticks and started_at.
	bool Store::impl_t::read_attempt( const Statement& row, job_t& job, written_attempt_t& written ) {
		written.m_id         = row.integer( 0 );
		written.m_session_id = row.integer( 1 );

		attempt_t& attempt   = job.m_attempt;
		attempt.m_result     = static_cast< attempt_result_t >( row.integer( 2 ) );
		attempt.m_ticks      = static_cast< std::int32_t >( row.integer( 3 ) );
		attempt.m_started_at = row.integer( 4 );

		job.m_splits.clear( );
		job.m_finish         = { };
		job.m_finish.m_ticks = attempt.m_ticks;

		Statement splits{ m_database,
		                  "select name, ticks from attempt_splits where attempt_id = ? order by position" };
		splits.bind( 1, written.m_id );

		while( splits.next( ) )
			job.m_splits.push_back( read_split( splits, 0, 1 ) );

		return splits.error( ) == SQLITE_OK;
	}

	// the name of the finish isn't stored with an attempt (record_attempt), only its gold is: the player's own gold that
	// no split has the name of. empty when the run didn't set it; a full game run has none.
	std::string Store::impl_t::finish_name( const written_attempt_t& chamber, const job_t& run ) {
		if( run.m_splits.empty( ) )
			return { };

		Statement names{ m_database,
		                 "select name from golds g where map = ?1 and category = ?2 and source = 0 and ticks = ?3 "
		                 "and not exists ( select 1 from attempts a join attempt_splits s on s.attempt_id = a.id "
		                 "where a.map = ?1 and a.category = ?2 and a.source = '' and s.name in ( g.name, "
		                 "g.name || ' Blue', g.name || ' Orange', 'Blue ' || g.name, 'Orange ' || g.name ) )" };
		bind_chamber( names, chamber.m_map, chamber.m_category );
		names.bind( 3, run.m_attempt.m_ticks - run.m_splits.back( ).m_ticks );

		return names.next( ) ? names.text( 0 ) : std::string{ };
	}

	// the golds that the run had set, or that are as fast, wait for the attempts left. they keep their places.
	bool Store::impl_t::reopen_golds( const written_attempt_t& chamber, const job_t& run ) {
		Statement reopen{ m_database, "update golds set ticks = ?3 where map = ?1 and category = ?2 and source = 0 "
		                              "and name = ?4 and ticks = ?5" };

		std::array< split_t, max_run_segments > segments{ };

		const std::size_t count = run_segments( run.m_splits.data( ), run.m_splits.size( ), run.m_finish,
		                                        segments.data( ), segments.size( ) );
		for( std::size_t index = 0; index < count; ++index ) {
			bind_chamber( reopen, chamber.m_map, chamber.m_category );
			reopen.bind( 3, open_gold );
			reopen.bind( 4, field( segments[ index ].m_name ) );
			reopen.bind( 5, segments[ index ].m_ticks );

			if( reopen.run( ) != SQLITE_OK )
				return false;
		}

		return true;
	}

	// the attempt, whose splits go with it, and the chamber's PB and PB history. the boards' rows stay.
	bool Store::impl_t::delete_run( const written_attempt_t& chamber ) {
		for( const char* sql : { "delete from pbs where map = ? and category = ?",
		                         "delete from pb_history where map = ? and category = ? and source = 0" } ) {
			Statement remove{ m_database, sql };
			bind_chamber( remove, chamber.m_map, chamber.m_category );

			if( remove.run( ) != SQLITE_OK )
				return false;
		}

		Statement remove{ m_database, "delete from attempts where id = ?" };
		remove.bind( 1, chamber.m_id );

		return remove.run( ) == SQLITE_OK;
	}

	// goes through the attempts left in the order they were played, as if each were recorded now.
	bool Store::impl_t::write_bests_again( written_attempt_t& written, const std::string& finish ) {
		// the golds to beat. those that the run hadn't set stay as they are: no segment beats 0.
		Statement golds{ m_database, "select name, case ticks when ?3 then ticks else 0 end from golds "
		                             "where map = ?1 and category = ?2 order by position limit ?4" };
		bind_chamber( golds, written.m_map, written.m_category );
		golds.bind( 3, open_gold );
		golds.bind( 4, static_cast< std::int64_t >( max_store_splits ) );

		written.m_golds.clear( );
		while( golds.next( ) )
			written.m_golds.push_back( read_split( golds, 0, 1 ) );

		if( golds.error( ) != SQLITE_OK )
			return false;

		// no PB before the first one.
		written.m_previous_pb = no_time;

		job_t     attempt{ };
		Statement attempts{ m_database,
		                    "select id, session_id, result, ticks, started_at from attempts "
		                    "where map = ? and category = ? and source = '' and practice = 0 order by id" };
		bind_chamber( attempts, written.m_map, written.m_category );

		while( attempts.next( ) ) {
			if( !read_attempt( attempts, attempt, written ) )
				return false;

			// a finished one has the segment to the finish too.
			if( attempt.m_attempt.m_result == attempt_result_t::finished && !attempt.m_splits.empty( ) )
				copy_text( attempt.m_finish.m_name, finish );

			if( !write_bests( attempt, written ) )
				return false;

			if( written.m_pb )
				written.m_previous_pb = attempt.m_attempt.m_ticks;
		}

		if( attempts.error( ) != SQLITE_OK )
			return false;

		// A board time may have been hidden by the run, and may still beat the remaining attempts.
		Statement restore{ m_database, "update golds set ticks = board_ticks, source = 1 "
		                               "where map = ? and category = ? and board_ticks < ticks" };
		bind_chamber( restore, written.m_map, written.m_category );
		if( restore.run( ) != SQLITE_OK )
			return false;

		// what no attempt left has is no gold any more.
		Statement remove{ m_database, "delete from golds where map = ? and category = ? and ticks = ?" };
		bind_chamber( remove, written.m_map, written.m_category );
		remove.bind( 3, open_gold );

		return remove.run( ) == SQLITE_OK;
	}
}

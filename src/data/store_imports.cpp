#include "store_impl.h"

#include "text.h"

// the store's imports: what comes from the boards or another timer, written
// beside the player's own rows.

namespace p2sr {
	using namespace store_database;

	// the boards' PBs and PB history of a category are replaced as a
	// whole, so an import run again leaves one copy of each; local rows
	// stay. golds are one row per split name anyway: an imported one
	// takes the new import's time and keeps its place. the cache is
	// rebuilt from disk afterwards: an import is rare and touches every
	// chamber.
	bool Store::impl_t::write_import( const job_t& job ) {
		if( !job.m_import )
			return false;

		const std::string& category = job.m_owner;
		for( const char* sql : { "delete from board_pbs where category = ?",
		                         "delete from pb_history where category = ? and source = 1" } ) {
			Statement remove{ m_database, sql };
			remove.bind( 1, category );

			if( remove.run( ) != SQLITE_OK )
				return false;
		}

		Statement pb{ m_database, "insert into board_pbs ( map, category, ticks, set_at ) values ( ?, ?, ?, ? ) on "
		                          "conflict ( map, category ) "
		                          "do update set ticks = excluded.ticks, set_at = excluded.set_at where "
		                          "excluded.ticks < board_pbs.ticks" };

		for( const board_pb_t& board : job.m_import->m_pbs ) {
			pb.bind( 1, field( board.m_map, sizeof( board.m_map ) ) );
			pb.bind( 2, category );
			pb.bind( 3, static_cast< std::int64_t >( board.m_ticks ) );
			pb.bind( 4, board.m_set_at );

			if( pb.run( ) != SQLITE_OK )
				return false;
		}

		Statement history{ m_database, "insert into pb_history ( map, category, ticks, previous_ticks, set_at, "
		                               "session_id, source ) values ( ?, ?, ?, ?, ?, null, 1 )" };

		for( const pb_t& record : job.m_import->m_history ) {
			history.bind( 1, field( record.m_map, sizeof( record.m_map ) ) );
			history.bind( 2, category );
			history.bind( 3, static_cast< std::int64_t >( record.m_ticks ) );
			history.bind( 4, static_cast< std::int64_t >( record.m_previous_ticks ) );
			history.bind( 5, record.m_set_at );

			if( history.run( ) != SQLITE_OK )
				return false;
		}

		// a local gold as good or better stays the player's own; a new
		// name goes after the chamber's other golds.
		Statement gold{
		    m_database,
		    "insert into golds ( map, category, name, position, ticks, source ) values ( ?1, ?2, ?3, "
		    "coalesce( ( select max( position ) + 1 from golds where map = ?1 and category = ?2 ), 0 ), ?4, 1 ) "
		    "on conflict ( map, category, name ) do update set ticks = excluded.ticks, source = 1 where "
		    "golds.source = 1 or excluded.ticks < golds.ticks" };

		for( const board_gold_t& board : job.m_import->m_golds ) {
			gold.bind( 1, field( board.m_map, sizeof( board.m_map ) ) );
			gold.bind( 2, category );
			gold.bind( 3, field( board.m_segment.m_name, sizeof( board.m_segment.m_name ) ) );
			gold.bind( 4, static_cast< std::int64_t >( board.m_segment.m_ticks ) );

			if( gold.run( ) != SQLITE_OK )
				return false;
		}

		return load_cache( ) == SQLITE_OK;
	}

	// another timer's import replaces that source's earlier one for the
	// category as a whole; the player's own rows are never touched.
	// the cache is rebuilt from disk afterwards, as for import_board.
	bool Store::impl_t::write_splits_import( const job_t& job ) {
		if( !job.m_splits_import )
			return false;

		const splits_data_t& data   = *job.m_splits_import;
		const std::string    source = field( data.m_import.m_source, sizeof( data.m_import.m_source ) );
		const std::string    map    = field( data.m_import.m_map, sizeof( data.m_import.m_map ) );

		const std::string category = field( data.m_import.m_category, sizeof( data.m_import.m_category ) );
		if( !delete_splits_import( source, category ) )
			return false;

		Statement import{ m_database, "insert into split_imports ( source, map, category, pb_ticks, attempts, "
		                              "finished ) values ( ?, ?, ?, ?, ?, ? )" };
		import.bind( 1, source );
		import.bind( 2, map );
		import.bind( 3, category );
		import.bind( 4, static_cast< std::int64_t >( data.m_import.m_pb_ticks ) );
		import.bind( 5, static_cast< std::int64_t >( data.m_import.m_attempts ) );
		import.bind( 6, static_cast< std::int64_t >( data.m_import.m_finished ) );

		if( import.run( ) != SQLITE_OK )
			return false;

		Statement  row{ m_database, "insert into split_import_rows ( source, map, category, kind, position, name, "
		                            "ticks, previous_ticks, set_at ) values ( ?, ?, ?, ?, ?, ?, ?, ?, ? )" };
		const auto add = [ & ]( std::int64_t kind, std::size_t position, const std::string& name, std::int32_t ticks,
		                        std::int32_t previous, std::int64_t set_at ) {
			row.bind( 1, source );
			row.bind( 2, map );
			row.bind( 3, category );
			row.bind( 4, kind );
			row.bind( 5, static_cast< std::int64_t >( position ) );
			row.bind( 6, name );
			row.bind( 7, static_cast< std::int64_t >( ticks ) );
			row.bind( 8, static_cast< std::int64_t >( previous ) );
			row.bind( 9, set_at );

			return row.run( ) == SQLITE_OK;
		};

		for( std::size_t index = 0; index < data.m_pb_splits.size( ); ++index ) {
			const split_t& split = data.m_pb_splits[ index ];
			if( !add( 0, index, field( split.m_name, sizeof( split.m_name ) ), split.m_ticks, no_time, 0 ) )
				return false;
		}

		for( std::size_t index = 0; index < data.m_golds.size( ); ++index ) {
			const split_t& gold = data.m_golds[ index ];
			if( !add( 1, index, field( gold.m_name, sizeof( gold.m_name ) ), gold.m_ticks, no_time, 0 ) )
				return false;
		}

		for( std::size_t index = 0; index < data.m_history.size( ); ++index ) {
			const pb_t& pb = data.m_history[ index ];
			if( !add( 2, index, std::string{ }, pb.m_ticks, pb.m_previous_ticks, pb.m_set_at ) )
				return false;
		}

		return load_cache( ) == SQLITE_OK;
	}

	bool Store::impl_t::write_splits_remove( const job_t& job ) {
		return delete_splits_import( job.m_owner, job.m_key ) && load_cache( ) == SQLITE_OK;
	}

	// an empty category removes every one of the source's imports, with
	// its attempts (their splits go with them) and the sessions left empty.
	bool Store::impl_t::delete_splits_import( const std::string& source, const std::string& category ) {
		for( const char* sql : { "delete from split_imports where source = ?1 and ( ?2 = '' or category = ?2 )",
		                         "delete from split_import_rows where source = ?1 and ( ?2 = '' or category = ?2 )",
		                         "delete from attempts where source = ?1 and ( ?2 = '' or category = ?2 )",
		                         "delete from sessions where source = ?1 and not exists ( select 1 from attempts a "
		                         "where a.session_id = sessions.id )" } ) {
			Statement remove{ m_database, sql };
			remove.bind( 1, source );
			remove.bind( 2, category );

			if( remove.run( ) != SQLITE_OK )
				return false;
		}

		return true;
	}

	// removes the source's earlier attempts for the chambers data names, and
	// the sessions left empty. the player's own attempts near each start are
	// looked up once per chamber, sorted, so a long history doesn't scan them
	// per attempt.
	bool Store::impl_t::replace_attempts( const attempts_data_t& data, own_starts_t& own ) {
		for( const imported_attempt_t& imported : data.m_attempts ) {
			const attempt_t& attempt = imported.m_attempt;
			own[ { field( attempt.m_map, sizeof( attempt.m_map ) ),
			       field( attempt.m_category, sizeof( attempt.m_category ) ) } ];
		}

		Statement remove{ m_database, "delete from attempts where source = ? and map = ? and category = ?" };

		for( auto& [ chamber, times ] : own ) {
			remove.bind( 1, data.m_source );
			remove.bind( 2, chamber.first );
			remove.bind( 3, chamber.second );

			if( remove.run( ) != SQLITE_OK )
				return false;

			Statement starts{ m_database, "select started_at from attempts where source = '' and map = ? and "
			                              "category = ? order by started_at" };
			starts.bind( 1, chamber.first );
			starts.bind( 2, chamber.second );

			std::vector< std::int64_t >& list = times;
			if( each_row( starts, [ & ]( const Statement& row ) { list.push_back( row.integer( 0 ) ); } ) != SQLITE_OK )
				return false;
		}

		Statement orphans{ m_database, "delete from sessions where source = ? and not exists ( select 1 from "
		                               "attempts a where a.session_id = sessions.id )" };
		orphans.bind( 1, data.m_source );

		return orphans.run( ) == SQLITE_OK;
	}

	// another timer's attempts replace its earlier ones for each chamber
	// they name. the cache is rebuilt from disk afterwards.
	bool Store::impl_t::write_attempts_import( const job_t& job ) {
		if( !job.m_attempts_import )
			return false;

		const attempts_data_t& data = *job.m_attempts_import;
		own_starts_t           own;

		if( !replace_attempts( data, own ) )
			return false;

		Statement session{ m_database, "insert into sessions ( started_at, source ) values ( ?, ? )" };
		Statement insert{ m_database, "insert into attempts ( session_id, map, category, result, ticks, "
		                              "started_at, coop, practice, demo, source ) "
		                              "values ( ?, ?, ?, ?, ?, ?, ?, 0, '', ? )" };
		Statement split{ m_database, insert_split_sql };

		// the import's session numbers to the rows made for them, each
		// made with its first attempt kept (they come oldest first).
		std::map< std::uint32_t, std::int64_t > sessions;

		for( const imported_attempt_t& imported : data.m_attempts ) {
			const attempt_t&  attempt  = imported.m_attempt;
			const std::string map      = field( attempt.m_map, sizeof( attempt.m_map ) );
			const std::string category = field( attempt.m_category, sizeof( attempt.m_category ) );

			const std::vector< std::int64_t >& times = own[ { map, category } ];

			const auto near = std::lower_bound( times.begin( ), times.end( ),
			                                    attempt.m_started_at - import_overlap_seconds );
			if( near != times.end( ) && *near <= attempt.m_started_at + import_overlap_seconds )
				continue;

			auto known = sessions.find( imported.m_session );
			if( known == sessions.end( ) ) {
				session.bind( 1, attempt.m_started_at );
				session.bind( 2, data.m_source );

				if( session.run( ) != SQLITE_OK )
					return false;

				known = sessions.emplace( imported.m_session, sqlite3_last_insert_rowid( m_database ) ).first;
			}

			insert.bind( 1, known->second );
			insert.bind( 2, map );
			insert.bind( 3, category );
			insert.bind( 4, static_cast< std::int64_t >( attempt.m_result ) );
			insert.bind( 5, static_cast< std::int64_t >( attempt.m_ticks ) );
			insert.bind( 6, attempt.m_started_at );
			insert.bind( 7, static_cast< std::int64_t >( attempt.m_coop ) );
			insert.bind( 8, data.m_source );

			if( insert.run( ) != SQLITE_OK )
				return false;

			if( !insert_splits( split, sqlite3_last_insert_rowid( m_database ),
			                    data.m_splits.data( ) + imported.m_first_split, imported.m_split_count ) )
				return false;
		}

		return load_cache( ) == SQLITE_OK;
	}
}

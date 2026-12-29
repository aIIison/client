#include "store_impl.h"

// the store's imports: what comes from the boards or another timer, written
// beside the player's own rows.

namespace p2sr {
	using store_database::field;
	using store_database::Statement;

	namespace {
		// what a row of split_import_rows holds; the numbers are in the database.
		enum class import_kind_t : std::uint8_t {
			pb_split = 0,
			gold     = 1,
			history  = 2,
		};

		// one row of split_import_rows, beside the import it belongs to.
		struct import_row_t {
			import_kind_t m_kind;
			std::size_t   m_position;
			std::string   m_name;  // none for the PB history
			std::int32_t  m_ticks;
			std::int32_t  m_previous_ticks{ no_time };  // PB history only
			std::int64_t  m_set_at{ };                  // PB history only
		};

		bool insert_import_row( Statement& insert, const splits_import_t& import, const import_row_t& row ) {
			insert.bind( 1, field( import.m_source ) );
			insert.bind( 2, field( import.m_map ) );
			insert.bind( 3, field( import.m_category ) );
			insert.bind( 4, static_cast< std::int64_t >( row.m_kind ) );
			insert.bind( 5, static_cast< std::int64_t >( row.m_position ) );
			insert.bind( 6, row.m_name );
			insert.bind( 7, row.m_ticks );
			insert.bind( 8, row.m_previous_ticks );
			insert.bind( 9, row.m_set_at );

			return insert.run( ) == SQLITE_OK;
		}
	}

	// -- the player's own data from the boards --

	// the boards' PBs and PB history of a category are replaced as a whole, so an import run again leaves one
	// copy of each; local rows stay. golds are one row per split name anyway: an imported one takes the new
	// import's time and keeps its place.
	bool Store::impl_t::write_import( const job_t& job ) {
		if( !job.m_import )
			return false;

		// take away what the last import brought.
		const std::string& category = job.m_owner;
		for( const char* sql : { "delete from board_pbs where category = ?",
		                         "delete from pb_history where category = ? and source = 1" } ) {
			Statement remove{ m_database, sql };
			remove.bind( 1, category );

			if( remove.run( ) != SQLITE_OK )
				return false;
		}

		if( !write_board_pbs( category, job.m_import->m_pbs ) )
			return false;

		if( !write_board_history( category, job.m_import->m_history ) )
			return false;

		if( !write_board_golds( category, job.m_import->m_golds ) )
			return false;

		// an import is rare and touches every chamber, so the whole cache is rebuilt from disk.
		return load_cache( ) == SQLITE_OK;
	}

	// a map that comes twice keeps its faster time.
	bool Store::impl_t::write_board_pbs( const std::string& category, const std::vector< board_pb_t >& pbs ) {
		Statement insert{ m_database, "insert into board_pbs ( map, category, ticks, set_at ) values ( ?, ?, ?, ? ) on "
		                              "conflict ( map, category ) "
		                              "do update set ticks = excluded.ticks, set_at = excluded.set_at where "
		                              "excluded.ticks < board_pbs.ticks" };

		for( const board_pb_t& pb : pbs ) {
			insert.bind( 1, field( pb.m_map ) );
			insert.bind( 2, category );
			insert.bind( 3, pb.m_ticks );
			insert.bind( 4, pb.m_set_at );

			if( insert.run( ) != SQLITE_OK )
				return false;
		}

		return true;
	}

	bool Store::impl_t::write_board_history( const std::string& category, const std::vector< pb_t >& history ) {
		Statement insert{ m_database, "insert into pb_history ( map, category, ticks, previous_ticks, set_at, "
		                              "session_id, source ) values ( ?, ?, ?, ?, ?, null, 1 )" };

		for( const pb_t& pb : history ) {
			insert.bind( 1, field( pb.m_map ) );
			insert.bind( 2, category );
			insert.bind( 3, pb.m_ticks );
			insert.bind( 4, pb.m_previous_ticks );
			insert.bind( 5, pb.m_set_at );

			if( insert.run( ) != SQLITE_OK )
				return false;
		}

		return true;
	}

	// a local gold as good or better stays the player's own; a new name goes after the chamber's other golds.
	bool Store::impl_t::write_board_golds( const std::string& category, const std::vector< board_gold_t >& golds ) {
		Statement insert{
		    m_database,
		    "insert into golds ( map, category, name, position, ticks, source, board_ticks ) values ( ?1, ?2, ?3, "
		    "coalesce( ( select max( position ) + 1 from golds where map = ?1 and category = ?2 ), 0 ), ?4, 1, ?4 ) "
		    "on conflict ( map, category, name ) do update set board_ticks = ?4, "
		    "ticks = case when source = 1 then ?4 else min( ticks, ?4 ) end, "
		    "source = ( source = 1 or ?4 < ticks )" };

		for( const board_gold_t& gold : golds ) {
			insert.bind( 1, field( gold.m_map ) );
			insert.bind( 2, category );
			insert.bind( 3, field( gold.m_segment.m_name ) );
			insert.bind( 4, gold.m_segment.m_ticks );

			if( insert.run( ) != SQLITE_OK )
				return false;
		}

		return true;
	}

	// -- another timer's splits --

	// an import replaces its source's earlier one for the category as a whole; the player's own rows are never
	// touched.
	bool Store::impl_t::write_splits_import( const job_t& job ) {
		if( !job.m_splits_import )
			return false;

		const splits_data_t&   data   = *job.m_splits_import;
		const splits_import_t& import = data.m_import;
		if( !delete_splits_import( field( import.m_source ), field( import.m_category ) ) )
			return false;

		if( !insert_import( import ) || !insert_import_rows( data ) )
			return false;

		// as rare as a board import, so the cache is rebuilt from disk too.
		return load_cache( ) == SQLITE_OK;
	}

	// the import itself: its PB and attempt counts.
	bool Store::impl_t::insert_import( const splits_import_t& import ) {
		Statement insert{ m_database, "insert into split_imports ( source, map, category, pb_ticks, attempts, "
		                              "finished ) values ( ?, ?, ?, ?, ?, ? )" };
		insert.bind( 1, field( import.m_source ) );
		insert.bind( 2, field( import.m_map ) );
		insert.bind( 3, field( import.m_category ) );
		insert.bind( 4, import.m_pb_ticks );
		insert.bind( 5, import.m_attempts );
		insert.bind( 6, import.m_finished );

		return insert.run( ) == SQLITE_OK;
	}

	// what belongs to it: the PB's splits, the golds and the PB history.
	bool Store::impl_t::insert_import_rows( const splits_data_t& data ) {
		Statement insert{ m_database, "insert into split_import_rows ( source, map, category, kind, position, name, "
		                              "ticks, previous_ticks, set_at ) values ( ?, ?, ?, ?, ?, ?, ?, ?, ? )" };

		// each kind counts its positions from 0.
		for( std::size_t index = 0; index < data.m_pb_splits.size( ); ++index ) {
			import_row_t row{ };
			row.m_kind     = import_kind_t::pb_split;
			row.m_position = index;
			row.m_name     = field( data.m_pb_splits[ index ].m_name );
			row.m_ticks    = data.m_pb_splits[ index ].m_ticks;

			if( !insert_import_row( insert, data.m_import, row ) )
				return false;
		}

		for( std::size_t index = 0; index < data.m_golds.size( ); ++index ) {
			import_row_t row{ };
			row.m_kind     = import_kind_t::gold;
			row.m_position = index;
			row.m_name     = field( data.m_golds[ index ].m_name );
			row.m_ticks    = data.m_golds[ index ].m_ticks;

			if( !insert_import_row( insert, data.m_import, row ) )
				return false;
		}

		for( std::size_t index = 0; index < data.m_history.size( ); ++index ) {
			import_row_t row{ };
			row.m_kind           = import_kind_t::history;
			row.m_position       = index;
			row.m_ticks          = data.m_history[ index ].m_ticks;
			row.m_previous_ticks = data.m_history[ index ].m_previous_ticks;
			row.m_set_at         = data.m_history[ index ].m_set_at;

			if( !insert_import_row( insert, data.m_import, row ) )
				return false;
		}

		return true;
	}

	bool Store::impl_t::write_splits_remove( const job_t& job ) {
		return delete_splits_import( job.m_owner, job.m_key ) && load_cache( ) == SQLITE_OK;
	}

	// an empty category removes every one of the source's imports, with its attempts (their splits go with
	// them) and the sessions left empty.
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

	// -- another timer's attempts --

	// removes the source's earlier attempts for the chambers data names, and the sessions left empty. own gets
	// the starts of the player's own attempts there, looked up once per chamber, so a long history doesn't
	// scan them per attempt.
	bool Store::impl_t::replace_attempts( const attempts_data_t& data, own_starts_t& own ) {
		// an entry for every chamber the import names.
		for( const imported_attempt_t& imported : data.m_attempts ) {
			const attempt_t& attempt = imported.m_attempt;
			own.try_emplace( { field( attempt.m_map ), field( attempt.m_category ) } );
		}

		Statement remove{ m_database, "delete from attempts where source = ? and map = ? and category = ?" };

		for( auto& [ chamber, own_starts ] : own ) {
			// the source's earlier attempts go.
			remove.bind( 1, data.m_source );
			remove.bind( 2, chamber.first );
			remove.bind( 3, chamber.second );

			if( remove.run( ) != SQLITE_OK )
				return false;

			// when the player's own there started.
			Statement starts{ m_database, "select started_at from attempts where source = '' and map = ? and "
			                              "category = ? order by started_at" };
			starts.bind( 1, chamber.first );
			starts.bind( 2, chamber.second );

			while( starts.next( ) )
				own_starts.push_back( starts.integer( 0 ) );

			if( starts.error( ) != SQLITE_OK )
				return false;
		}

		Statement orphans{ m_database, "delete from sessions where source = ? and not exists ( select 1 from "
		                               "attempts a where a.session_id = sessions.id )" };
		orphans.bind( 1, data.m_source );

		return orphans.run( ) == SQLITE_OK;
	}

	// whether the player's own attempts (their starts, sorted) hold this one: another timer that ran beside us
	// starts within a few seconds.
	bool Store::impl_t::recorded_here( const std::vector< std::int64_t >& starts, std::int64_t started_at ) {
		const auto near = std::lower_bound( starts.begin( ), starts.end( ), started_at - import_overlap_seconds );
		return near != starts.end( ) && *near <= started_at + import_overlap_seconds;
	}

	// another timer's attempts replace its earlier ones for each chamber they name.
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

		// the import's session numbers to the rows made for them, each made with its first attempt kept
		// (they come oldest first).
		std::map< std::uint32_t, std::int64_t > sessions;

		for( const imported_attempt_t& imported : data.m_attempts ) {
			const attempt_t&  attempt  = imported.m_attempt;
			const std::string map      = field( attempt.m_map );
			const std::string category = field( attempt.m_category );

			// the player's own record of it wins.
			if( recorded_here( own[ { map, category } ], attempt.m_started_at ) )
				continue;

			// the first attempt of its session?
			auto known = sessions.find( imported.m_session );
			if( known == sessions.end( ) ) {
				session.bind( 1, attempt.m_started_at );
				session.bind( 2, data.m_source );

				if( session.run( ) != SQLITE_OK )
					return false;

				known = sessions.emplace( imported.m_session, sqlite3_last_insert_rowid( m_database ) ).first;
			}

			// the attempt, then its splits.
			insert.bind( 1, known->second );
			insert.bind( 2, map );
			insert.bind( 3, category );
			insert.bind( 4, static_cast< std::int64_t >( attempt.m_result ) );
			insert.bind( 5, attempt.m_ticks );
			insert.bind( 6, attempt.m_started_at );
			insert.bind( 7, attempt.m_coop );
			insert.bind( 8, data.m_source );

			if( insert.run( ) != SQLITE_OK )
				return false;

			const std::int64_t id     = sqlite3_last_insert_rowid( m_database );
			const split_t*     splits = data.m_splits.data( ) + imported.m_first_split;
			if( !insert_splits( split, id, splits, imported.m_split_count ) )
				return false;
		}

		return load_cache( ) == SQLITE_OK;
	}
}

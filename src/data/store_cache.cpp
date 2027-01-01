#include "store_impl.h"

#include "store_schema.h"
#include "text.h"

#include <cstring>

// the store's cache rebuilt from disk: one load_ function per thing it holds.

namespace p2sr {
	using store_database::Statement;

	namespace {
		// every PB history row, for the two loads that read them: the player's own and the boards' as
		// pb_history keeps them, and another timer's import as source 2, after them on a tie.
		constexpr const char* pb_rows{
		    "select map, category, ticks, previous_ticks, set_at, source, id from pb_history union all "
		    "select map, category, ticks, previous_ticks, set_at, 2, -1 - position from split_import_rows where kind = "
		    "2" };

		// a pb_rows row: map, category, ticks, previous_ticks, set_at, source.
		pb_t read_pb( const Statement& row ) {
			pb_t pb{ };
			copy_text( pb.m_map, row.text( 0 ) );
			copy_text( pb.m_category, row.text( 1 ) );
			pb.m_ticks          = static_cast< std::int32_t >( row.integer( 2 ) );
			pb.m_previous_ticks = static_cast< std::int32_t >( row.integer( 3 ) );
			pb.m_set_at         = row.integer( 4 );
			pb.m_board          = row.integer( 5 ) == 1;

			return pb;
		}
	}

	// when the store opens, and if a commit failed, so the cache never shows what the disk doesn't have.
	int Store::impl_t::load_cache( ) {
		// the mods' values are kept apart from the rest.
		std::map< mod_key_t, std::string > mod_values;
		int                                result = load_mod_values( mod_values );

		if( result == SQLITE_OK )
			result = load_records( );

		if( result != SQLITE_OK )
			return result;

		const std::lock_guard lock{ m_mod_mutex };
		m_mod_values = std::move( mod_values );

		return SQLITE_OK;
	}

	// when a run was deleted, too. a mod's value that is still queued stays in memory.
	int Store::impl_t::load_records( ) {
		// build a new cache on the side, so readers keep the old one meanwhile.
		cache_t cache{ };
		cache.m_session    = { };
		cache.m_in_session = false;

		for( const auto load :
		     { &impl_t::load_attempt_counts, &impl_t::load_pbs, &impl_t::load_times, &impl_t::load_runs,
		       &impl_t::load_resets, &impl_t::load_golds, &impl_t::load_recent_pbs, &impl_t::load_chamber_pbs, &impl_t::load_board_pbs,
		       &impl_t::load_splits_imports, &impl_t::load_demos } ) {
			const int result = ( this->*load )( cache );
			if( result != SQLITE_OK )
				return result;
		}

		// a reload in the middle of a session keeps the session's numbers.
		if( m_session_id ) {
			const int result = load_session( cache );
			if( result != SQLITE_OK )
				return result;
		}

		// everything was read: put it in place.
		const std::lock_guard lock{ m_cache_mutex };
		m_cache = std::move( cache );

		return SQLITE_OK;
	}

	int Store::impl_t::load_attempt_counts( cache_t& cache ) {
		Statement rows{ m_database, "select map, category, count( * ), sum( result = 0 ), max( started_at ) "
		                            "from attempts group by map, category" };

		while( rows.next( ) ) {
			chamber_stats_t& stats  = add_chamber( cache, rows.text( 0 ), rows.text( 1 ) ).m_stats;
			stats.m_attempts        = static_cast< std::uint32_t >( rows.integer( 2 ) );
			stats.m_finished        = static_cast< std::uint32_t >( rows.integer( 3 ) );
			stats.m_last_attempt_at = rows.integer( 4 );
		}

		return rows.error( );
	}

	// the player's own PBs, a row per split.
	int Store::impl_t::load_pbs( cache_t& cache ) {
		Statement rows{ m_database, "select p.map, p.category, p.ticks, s.name, s.ticks from pbs p left join "
		                            "attempt_splits s on s.attempt_id = p.attempt_id "
		                            "order by p.map, p.category, s.position" };

		while( rows.next( ) ) {
			chamber_t& chamber         = add_chamber( cache, rows.text( 0 ), rows.text( 1 ) );
			chamber.m_stats.m_pb_ticks = static_cast< std::int32_t >( rows.integer( 2 ) );

			// a PB without splits has one row, with no split in it.
			if( !rows.null( 3 ) && chamber.m_pb_splits.size( ) < max_store_splits )
				chamber.m_pb_splits.push_back( read_split( rows, 3, 4 ) );
		}

		return rows.error( );
	}

	// a chamber's last finished times.
	int Store::impl_t::load_times( cache_t& cache ) {
		Statement rows{ m_database, "select map, category, ticks from ( select map, category, ticks, id, "
		                            "started_at, row_number( ) over "
		                            "( partition by map, category order by started_at desc, id desc ) as "
		                            "recent from attempts where result = 0 and practice = 0 ) "
		                            "where recent <= ? order by map, category, started_at, id" };
		rows.bind( 1, static_cast< std::int64_t >( max_store_history ) );

		while( rows.next( ) ) {
			chamber_t& chamber = add_chamber( cache, rows.text( 0 ), rows.text( 1 ) );
			chamber.m_history.push_back( static_cast< std::int32_t >( rows.integer( 2 ) ) );
		}

		return rows.error( );
	}

	// a chamber's fastest runs. among equal ones the first is the PB, so it comes first.
	int Store::impl_t::load_runs( cache_t& cache ) {
		Statement rows{ m_database, "select r.map, r.category, r.id, r.ticks, r.started_at, p.attempt_id is not null, "
		                            "r.practice = 2 "
		                            "from ( select *, row_number( ) over ( partition by map, category order by ticks, id ) "
		                            "as place from attempts where result = 0 and practice <> 1 and source = '' ) r "
		                            "left join pbs p on p.attempt_id = r.id and p.map = r.map and p.category = r.category "
		                            "where r.place <= ? order by r.map, r.category, r.place" };
		rows.bind( 1, static_cast< std::int64_t >( max_store_history ) );

		while( rows.next( ) ) {
			run_t run{ };
			run.m_id          = rows.integer( 2 );
			run.m_ticks       = static_cast< std::int32_t >( rows.integer( 3 ) );
			run.m_started_at  = rows.integer( 4 );
			run.m_pb          = rows.integer( 5 ) != 0;
			run.m_reconnected = rows.integer( 6 ) != 0;
			add_chamber( cache, rows.text( 0 ), rows.text( 1 ) ).m_runs.push_back( run );
		}

		return rows.error( );
	}

	// how many reset attempts reached how many splits.
	int Store::impl_t::load_resets( cache_t& cache ) {
		Statement rows{ m_database, "select map, category, reached, count( * ) from ( select a.map, "
		                            "a.category, ( select count( * ) from attempt_splits s "
		                            "where s.attempt_id = a.id ) as reached from attempts a where a.result = "
		                            "? ) group by map, category, reached" };
		rows.bind( 1, static_cast< std::int64_t >( attempt_result_t::reset ) );

		while( rows.next( ) ) {
			chamber_t& chamber = add_chamber( cache, rows.text( 0 ), rows.text( 1 ) );
			const auto reached = static_cast< std::size_t >( rows.integer( 2 ) );
			const auto count   = static_cast< std::uint32_t >( rows.integer( 3 ) );
			count_reset( chamber, reached, count );
		}

		return rows.error( );
	}

	int Store::impl_t::load_golds( cache_t& cache ) {
		Statement rows{ m_database, "select map, category, name, ticks from golds order by map, category, position" };

		while( rows.next( ) ) {
			chamber_t& chamber = add_chamber( cache, rows.text( 0 ), rows.text( 1 ) );
			if( chamber.m_golds.size( ) < max_store_splits )
				chamber.m_golds.push_back( read_split( rows, 2, 3 ) );
		}

		return rows.error( );
	}

	// newest first by when they were set: an import adds older PBs after newer local ones.
	int Store::impl_t::load_recent_pbs( cache_t& cache ) {
		const std::string sql = std::string{ "select map, category, ticks, previous_ticks, set_at, source from ( " } +
		                        pb_rows + " ) order by set_at desc, id desc limit ?";
		Statement rows{ m_database, sql.c_str( ) };
		rows.bind( 1, static_cast< std::int64_t >( max_store_history ) );

		while( rows.next( ) )
			cache.m_recent_pbs.push_back( read_pb( rows ) );

		return rows.error( );
	}

	// each chamber's PB history, newest first.
	int Store::impl_t::load_chamber_pbs( cache_t& cache ) {
		const std::string sql =
		    std::string{ "select map, category, ticks, previous_ticks, set_at, source from ( select *, "
		                 "row_number( ) over "
		                 "( partition by map, category order by set_at desc, id desc ) as recent from ( " } +
		    pb_rows + " ) ) where recent <= ? order by map, category, set_at desc, id desc";
		Statement rows{ m_database, sql.c_str( ) };
		rows.bind( 1, static_cast< std::int64_t >( max_store_history ) );

		while( rows.next( ) )
			add_chamber( cache, rows.text( 0 ), rows.text( 1 ) ).m_pbs.push_back( read_pb( rows ) );

		return rows.error( );
	}

	int Store::impl_t::load_board_pbs( cache_t& cache ) {
		Statement rows{ m_database, "select map, category, ticks from board_pbs" };

		while( rows.next( ) ) {
			chamber_t& chamber       = add_chamber( cache, rows.text( 0 ), rows.text( 1 ) );
			chamber.m_board_pb_ticks = static_cast< std::int32_t >( rows.integer( 2 ) );
		}

		return rows.error( );
	}

	// another timer's imports: each chamber's attempt counts add up over the sources, its PB is the fastest
	// one's with that one's splits, and its golds the fastest per name.
	int Store::impl_t::load_splits_imports( cache_t& cache ) {
		Statement imports{ m_database, "select map, category, source, pb_ticks, attempts, finished from "
		                               "split_imports order by map, category, source" };

		while( imports.next( ) ) {
			chamber_t& chamber = add_chamber( cache, imports.text( 0 ), imports.text( 1 ) );
			chamber.m_import_attempts += static_cast< std::uint32_t >( imports.integer( 4 ) );
			chamber.m_import_finished += static_cast< std::uint32_t >( imports.integer( 5 ) );

			// is this source's PB the fastest so far?
			const auto ticks = static_cast< std::int32_t >( imports.integer( 3 ) );
			if( ticks == no_time || !beats( ticks, chamber.m_import_pb_ticks ) )
				continue;

			chamber.m_import_pb_ticks = ticks;
			chamber.m_import_source   = imports.text( 2 );
		}

		if( imports.error( ) != SQLITE_OK )
			return imports.error( );

		// the splits: kind 0 is the PB's, 1 the golds.
		Statement rows{ m_database, "select map, category, source, kind, name, ticks from split_import_rows where "
		                            "kind < 2 order by map, category, source, kind, position" };

		while( rows.next( ) ) {
			chamber_t&    chamber = add_chamber( cache, rows.text( 0 ), rows.text( 1 ) );
			const split_t split   = read_split( rows, 4, 5 );
			const bool    gold    = rows.integer( 3 ) != 0;

			if( gold )
				add_import_gold( chamber, split );
			else if( rows.text( 2 ) == chamber.m_import_source &&
			         chamber.m_import_pb_splits.size( ) < max_store_splits )
				chamber.m_import_pb_splits.push_back( split );
		}

		return rows.error( );
	}

	split_t Store::impl_t::read_split( const Statement& row, int name, int ticks ) {
		split_t split{ };
		copy_text( split.m_name, row.text( name ) );
		split.m_ticks = static_cast< std::int32_t >( row.integer( ticks ) );

		return split;
	}

	// an imported gold: the fastest of its name stays.
	void Store::impl_t::add_import_gold( chamber_t& chamber, const split_t& gold ) {
		std::vector< split_t >& golds = chamber.m_import_golds;

		const auto known = std::find_if( golds.begin( ), golds.end( ), [ & ]( const split_t& existing ) {
			return std::strcmp( existing.m_name, gold.m_name ) == 0;
		} );
		if( known != golds.end( ) )
			known->m_ticks = std::min( known->m_ticks, gold.m_ticks );
		else if( golds.size( ) < max_store_splits )
			golds.push_back( gold );
	}

	int Store::impl_t::load_demos( cache_t& cache ) {
		Statement rows{ m_database,
		                "select file, map, ticks, recorded_at, pb from demos order by recorded_at desc, rowid desc" };

		while( rows.next( ) ) {
			demo_t demo{ };
			copy_text( demo.m_file, rows.text( 0 ) );
			copy_text( demo.m_map, rows.text( 1 ) );
			demo.m_ticks       = static_cast< std::int32_t >( rows.integer( 2 ) );
			demo.m_recorded_at = rows.integer( 3 );
			demo.m_pb          = rows.integer( 4 ) != 0;
			cache.m_demos.push_back( demo );
		}

		return rows.error( );
	}

	int Store::impl_t::load_mod_values( std::map< mod_key_t, std::string >& values ) {
		Statement rows{ m_database, "select mod_id, key, value from mod_values" };

		while( rows.next( ) )
			values[ { rows.text( 0 ), rows.text( 1 ) } ] = rows.text( 2 );

		return rows.error( );
	}

	// the running session's numbers, counted again from its attempts and PBs.
	int Store::impl_t::load_session( cache_t& cache ) {
		cache.m_in_session = true;
		m_session_ticks    = 0;

		// when it started.
		Statement session{ m_database, "select started_at from sessions where id = ?" };
		session.bind( 1, m_session_id );

		while( session.next( ) )
			cache.m_session.m_started_at = session.integer( 0 );

		if( session.error( ) != SQLITE_OK )
			return session.error( );

		// its attempts on each chamber.
		Statement attempts{ m_database, "select map, category, count( * ), min( case when result = 0 and "
		                                "practice = 0 then ticks end ), sum( ticks ) "
		                                "from attempts where session_id = ? group by map, category" };
		attempts.bind( 1, m_session_id );

		while( attempts.next( ) ) {
			chamber_stats_t& stats   = add_chamber( cache, attempts.text( 0 ), attempts.text( 1 ) ).m_stats;
			stats.m_session_attempts = static_cast< std::uint32_t >( attempts.integer( 2 ) );

			if( !attempts.null( 3 ) )
				stats.m_session_best_ticks = static_cast< std::int32_t >( attempts.integer( 3 ) );

			cache.m_session.m_attempts += stats.m_session_attempts;
			m_session_ticks += attempts.integer( 4 );
		}

		if( attempts.error( ) != SQLITE_OK )
			return attempts.error( );

		// the PBs it set.
		Statement pbs{ m_database, "select count( * ) from pb_history where session_id = ?" };
		pbs.bind( 1, m_session_id );

		while( pbs.next( ) )
			cache.m_session.m_pbs = static_cast< std::uint32_t >( pbs.integer( 0 ) );

		cache.m_session.m_play_seconds = m_session_ticks / store_ticks_per_second;

		return pbs.error( );
	}

	// a reset attempt that reached max_store_splits or more counts in the last entry.
	void Store::impl_t::count_reset( chamber_t& chamber, std::size_t reached, std::uint32_t count ) {
		// make room up to that segment.
		const std::size_t segment = std::min( reached, max_store_splits );
		if( chamber.m_resets.size( ) <= segment )
			chamber.m_resets.resize( segment + 1 );

		chamber.m_resets[ segment ] += count;
	}
}

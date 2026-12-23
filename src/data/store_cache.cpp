#include "store_impl.h"

#include "store_schema.h"
#include "text.h"

#include <cstring>

// the store's cache rebuilt from disk: one load_ function per thing it holds.

namespace p2sr {
	using namespace store_database;

	namespace {
		// every PB history row for load_cache's two history reads: the
		// player's own and the boards' as pb_history keeps them, and
		// another timer's import as source 2, after them on a tie.
		constexpr const char* pb_rows{
		    "select map, category, ticks, previous_ticks, set_at, source, id from pb_history union all "
		    "select map, category, ticks, previous_ticks, set_at, 2, -1 - position from split_import_rows where kind = "
		    "2" };

		// one split of a row: its name and ticks columns.
		split_t read_split( const Statement& row, int name, int ticks ) {
			split_t split{ };
			copy_text( split.m_name, sizeof( split.m_name ), row.text( name ) );
			split.m_ticks = static_cast< std::int32_t >( row.integer( ticks ) );

			return split;
		}

		// a pb_rows row: map, category, ticks, previous_ticks, set_at, source.
		pb_t read_pb( const Statement& row ) {
			pb_t pb{ };
			copy_text( pb.m_map, sizeof( pb.m_map ), row.text( 0 ) );
			copy_text( pb.m_category, sizeof( pb.m_category ), row.text( 1 ) );
			pb.m_ticks          = static_cast< std::int32_t >( row.integer( 2 ) );
			pb.m_previous_ticks = static_cast< std::int32_t >( row.integer( 3 ) );
			pb.m_set_at         = row.integer( 4 );
			pb.m_board          = row.integer( 5 ) == 1;

			return pb;
		}
	}

	// when the store opens, and if a commit failed, so the cache never shows
	// what the disk doesn't have.
	int Store::impl_t::load_cache( ) {
		cache_t cache{ };
		cache.m_session    = { };
		cache.m_in_session = false;

		for( const auto load :
		     { &impl_t::load_attempt_counts, &impl_t::load_pbs, &impl_t::load_times, &impl_t::load_resets,
		       &impl_t::load_golds, &impl_t::load_recent_pbs, &impl_t::load_chamber_pbs, &impl_t::load_board_pbs,
		       &impl_t::load_splits_imports, &impl_t::load_demos } ) {
			const int result = ( this->*load )( cache );
			if( result != SQLITE_OK )
				return result;
		}

		std::map< mod_key_t, std::string > mod_values;
		int                                result = load_mod_values( mod_values );

		// a reload in the middle of a session keeps the session's numbers.
		if( result == SQLITE_OK && m_session_id )
			result = load_session( cache );

		if( result != SQLITE_OK )
			return result;

		{
			const std::lock_guard lock{ m_cache_mutex };
			m_cache = std::move( cache );
		}

		{
			const std::lock_guard lock{ m_mod_mutex };
			m_mod_values = std::move( mod_values );
		}

		return SQLITE_OK;
	}

	int Store::impl_t::load_attempt_counts( cache_t& cache ) {
		Statement chambers{ m_database, "select map, category, count( * ), sum( result = 0 ), max( started_at ) "
		                                "from attempts group by map, category" };

		return each_row( chambers, [ & ]( const Statement& row ) {
			chamber_t& chamber                = add_chamber( cache, row.text( 0 ), row.text( 1 ) );
			chamber.m_stats.m_attempts        = static_cast< std::uint32_t >( row.integer( 2 ) );
			chamber.m_stats.m_finished        = static_cast< std::uint32_t >( row.integer( 3 ) );
			chamber.m_stats.m_last_attempt_at = row.integer( 4 );
		} );
	}

	int Store::impl_t::load_pbs( cache_t& cache ) {
		Statement pbs{ m_database, "select p.map, p.category, p.ticks, s.name, s.ticks from pbs p left join "
		                           "attempt_splits s on s.attempt_id = p.attempt_id "
		                           "order by p.map, p.category, s.position" };

		return each_row( pbs, [ & ]( const Statement& row ) {
			chamber_t& chamber         = add_chamber( cache, row.text( 0 ), row.text( 1 ) );
			chamber.m_stats.m_pb_ticks = static_cast< std::int32_t >( row.integer( 2 ) );

			if( row.null( 3 ) || chamber.m_pb_splits.size( ) >= max_store_splits )
				return;

			chamber.m_pb_splits.push_back( read_split( row, 3, 4 ) );
		} );
	}

	// a chamber's last finished times.
	int Store::impl_t::load_times( cache_t& cache ) {
		Statement history{ m_database, "select map, category, ticks from ( select map, category, ticks, id, "
		                               "started_at, row_number( ) over "
		                               "( partition by map, category order by started_at desc, id desc ) as "
		                               "recent from attempts where result = 0 and practice = 0 ) "
		                               "where recent <= ? order by map, category, started_at, id" };
		history.bind( 1, static_cast< std::int64_t >( max_store_history ) );

		return each_row( history, [ & ]( const Statement& row ) {
			add_chamber( cache, row.text( 0 ), row.text( 1 ) )
			    .m_history.push_back( static_cast< std::int32_t >( row.integer( 2 ) ) );
		} );
	}

	int Store::impl_t::load_resets( cache_t& cache ) {
		Statement resets{ m_database, "select map, category, reached, count( * ) from ( select a.map, "
		                              "a.category, ( select count( * ) from attempt_splits s "
		                              "where s.attempt_id = a.id ) as reached from attempts a where a.result = "
		                              "? ) group by map, category, reached" };
		resets.bind( 1, static_cast< std::int64_t >( attempt_result_t::reset ) );

		return each_row( resets, [ & ]( const Statement& row ) {
			count_reset( add_chamber( cache, row.text( 0 ), row.text( 1 ) ),
			             static_cast< std::size_t >( row.integer( 2 ) ),
			             static_cast< std::uint32_t >( row.integer( 3 ) ) );
		} );
	}

	int Store::impl_t::load_golds( cache_t& cache ) {
		Statement golds{ m_database, "select map, category, name, ticks from golds order by map, category, position" };
		return each_row( golds, [ & ]( const Statement& row ) {
			chamber_t& chamber = add_chamber( cache, row.text( 0 ), row.text( 1 ) );
			if( chamber.m_golds.size( ) >= max_store_splits )
				return;

			chamber.m_golds.push_back( read_split( row, 2, 3 ) );
		} );
	}

	// newest first by when they were set: an import adds older PBs after
	// newer local ones.
	int Store::impl_t::load_recent_pbs( cache_t& cache ) {
		const std::string sql = std::string{ "select map, category, ticks, previous_ticks, set_at, source from ( " } +
		                        pb_rows + " ) order by set_at desc, id desc limit ?";
		Statement recent{ m_database, sql.c_str( ) };
		recent.bind( 1, static_cast< std::int64_t >( max_store_history ) );

		return each_row( recent, [ & ]( const Statement& row ) { cache.m_recent_pbs.push_back( read_pb( row ) ); } );
	}

	int Store::impl_t::load_chamber_pbs( cache_t& cache ) {
		const std::string sql =
		    std::string{ "select map, category, ticks, previous_ticks, set_at, source from ( select *, "
		                 "row_number( ) over "
		                 "( partition by map, category order by set_at desc, id desc ) as recent from ( " } +
		    pb_rows + " ) ) where recent <= ? order by map, category, set_at desc, id desc";
		Statement chamber_pbs{ m_database, sql.c_str( ) };
		chamber_pbs.bind( 1, static_cast< std::int64_t >( max_store_history ) );

		return each_row( chamber_pbs, [ & ]( const Statement& row ) {
			add_chamber( cache, row.text( 0 ), row.text( 1 ) ).m_pbs.push_back( read_pb( row ) );
		} );
	}

	int Store::impl_t::load_board_pbs( cache_t& cache ) {
		Statement board_pbs{ m_database, "select map, category, ticks from board_pbs" };
		return each_row( board_pbs, [ & ]( const Statement& row ) {
			add_chamber( cache, row.text( 0 ), row.text( 1 ) ).m_board_pb_ticks =
			    static_cast< std::int32_t >( row.integer( 2 ) );
		} );
	}

	// another timer's imports: each chamber's attempt counts add
	// up over the sources, its PB is the fastest one's with that one's
	// splits, and its golds the fastest per name.
	int Store::impl_t::load_splits_imports( cache_t& cache ) {
		Statement imports{ m_database, "select map, category, source, pb_ticks, attempts, finished from "
		                               "split_imports order by map, category, source" };
		int       result = each_row( imports, [ & ]( const Statement& row ) {
            chamber_t& chamber = add_chamber( cache, row.text( 0 ), row.text( 1 ) );
            chamber.m_import_attempts += static_cast< std::uint32_t >( row.integer( 4 ) );
            chamber.m_import_finished += static_cast< std::uint32_t >( row.integer( 5 ) );

            const auto ticks = static_cast< std::int32_t >( row.integer( 3 ) );
            if( ticks != no_time && ( chamber.m_import_pb_ticks == no_time || ticks < chamber.m_import_pb_ticks ) ) {
                chamber.m_import_pb_ticks = ticks;
                chamber.m_import_source   = row.text( 2 );
            }
        } );
		if( result != SQLITE_OK )
			return result;

		Statement rows{ m_database, "select map, category, source, kind, name, ticks from split_import_rows where "
		                            "kind < 2 order by map, category, source, kind, position" };

		return each_row( rows, [ & ]( const Statement& row ) {
			chamber_t&    chamber = add_chamber( cache, row.text( 0 ), row.text( 1 ) );
			const split_t split   = read_split( row, 4, 5 );

			if( row.integer( 3 ) == 0 ) {
				if( row.text( 2 ) == chamber.m_import_source && chamber.m_import_pb_splits.size( ) < max_store_splits )
					chamber.m_import_pb_splits.push_back( split );

				return;
			}

			const auto gold = std::find_if(
			    chamber.m_import_golds.begin( ), chamber.m_import_golds.end( ),
			    [ & ]( const split_t& existing ) { return std::strcmp( existing.m_name, split.m_name ) == 0; } );
			if( gold != chamber.m_import_golds.end( ) )
				gold->m_ticks = std::min( gold->m_ticks, split.m_ticks );
			else if( chamber.m_import_golds.size( ) < max_store_splits )
				chamber.m_import_golds.push_back( split );
		} );
	}

	int Store::impl_t::load_demos( cache_t& cache ) {
		Statement demos{ m_database,
		                 "select file, map, ticks, recorded_at, pb from demos order by recorded_at desc, rowid desc" };

		return each_row( demos, [ & ]( const Statement& row ) {
			demo_t demo{ };
			copy_text( demo.m_file, sizeof( demo.m_file ), row.text( 0 ) );
			copy_text( demo.m_map, sizeof( demo.m_map ), row.text( 1 ) );
			demo.m_ticks       = static_cast< std::int32_t >( row.integer( 2 ) );
			demo.m_recorded_at = row.integer( 3 );
			demo.m_pb          = row.integer( 4 ) != 0;
			cache.m_demos.push_back( demo );
		} );
	}

	int Store::impl_t::load_mod_values( std::map< mod_key_t, std::string >& values ) {
		Statement rows{ m_database, "select mod_id, key, value from mod_values" };
		return each_row(
		    rows, [ & ]( const Statement& row ) { values[ { row.text( 0 ), row.text( 1 ) } ] = row.text( 2 ); } );
	}

	int Store::impl_t::load_session( cache_t& cache ) {
		cache.m_in_session = true;
		m_session_ticks    = 0;

		Statement session{ m_database, "select started_at from sessions where id = ?" };
		session.bind( 1, m_session_id );
		int result = each_row( session,
		                       [ & ]( const Statement& row ) { cache.m_session.m_started_at = row.integer( 0 ); } );

		if( result == SQLITE_OK ) {
			Statement attempts{ m_database, "select map, category, count( * ), min( case when result = 0 and "
			                                "practice = 0 then ticks end ), sum( ticks ) "
			                                "from attempts where session_id = ? group by map, category" };
			attempts.bind( 1, m_session_id );
			result = each_row( attempts, [ & ]( const Statement& row ) {
				chamber_t& chamber                   = add_chamber( cache, row.text( 0 ), row.text( 1 ) );
				chamber.m_stats.m_session_attempts   = static_cast< std::uint32_t >( row.integer( 2 ) );
				chamber.m_stats.m_session_best_ticks = row.null( 3 ) ? no_time
				                                                     : static_cast< std::int32_t >( row.integer( 3 ) );
				cache.m_session.m_attempts += chamber.m_stats.m_session_attempts;
				m_session_ticks += row.integer( 4 );
			} );
		}

		if( result == SQLITE_OK ) {
			Statement pbs{ m_database, "select count( * ) from pb_history where session_id = ?" };
			pbs.bind( 1, m_session_id );
			result = each_row( pbs, [ & ]( const Statement& row ) {
				cache.m_session.m_pbs = static_cast< std::uint32_t >( row.integer( 0 ) );
			} );
		}

		cache.m_session.m_play_seconds = m_session_ticks / store_ticks_per_second;
		return result;
	}

	// a reset attempt that reached max_store_splits or more counts in the last entry.
	void Store::impl_t::count_reset( chamber_t& chamber, std::size_t reached, std::uint32_t count ) {
		const std::size_t segment = std::min( reached, max_store_splits );
		if( chamber.m_resets.size( ) <= segment )
			chamber.m_resets.resize( segment + 1 );

		chamber.m_resets[ segment ] += count;
	}
}

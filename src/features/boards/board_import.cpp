#include "board_import.h"

#include "board_maps.h"
#include "board_runs.h"
#include "checkpoints.h"
#include "challenge_mode/cm_model.h"
#include "text.h"
#include "ticks.h"
#include "run/timer.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <system_error>

namespace p2sr::boards {
	void import_pbs( const std::vector< leaderboard::score_t >& scores, std::vector< board_pb_t >& out ) {
		out.clear( );

		for( const leaderboard::score_t& score : scores ) {
			const std::int32_t index = board_map_index( score.m_map );
			if( index < 0 || score.m_score < 0 )
				continue;

			const char*        map   = cm_maps[ static_cast< std::size_t >( index ) ].m_file;
			const std::int32_t ticks = ticks_from_centiseconds( score.m_score, default_interval_per_tick );
			const auto         known = std::find_if(
                out.begin( ), out.end( ), [ & ]( const board_pb_t& pb ) { return std::strcmp( pb.m_map, map ) == 0; } );
			if( known != out.end( ) ) {
				known->m_ticks = std::min( known->m_ticks, ticks );
				continue;
			}

			board_pb_t pb{ };
			copy_text( pb.m_map, map );
			pb.m_ticks  = ticks;
			pb.m_set_at = leaderboard::timestamp_seconds( score.m_timestamp );
			out.push_back( pb );
		}
	}

	void import_history( const char* map, const std::vector< leaderboard::change_t >& changes,
	                     std::vector< pb_t >& out ) {
		const char* id = map ? board_map_id( map ) : nullptr;
		if( !id )
			return;

		// the chamber's runs only; each replaced the one after it, and the
		// oldest replaced nothing the boards know of.
		std::vector< const leaderboard::change_t* > runs;

		for( const leaderboard::change_t& change : changes ) {
			if( std::strcmp( change.m_map, id ) == 0 && change.m_score >= 0 )
				runs.push_back( &change );
		}

		for( std::size_t index = 0; index < runs.size( ); ++index ) {
			pb_t pb{ };
			copy_text( pb.m_map, map );
			copy_text( pb.m_category, timer::cm_category );
			pb.m_ticks          = ticks_from_centiseconds( runs[ index ]->m_score, default_interval_per_tick );
			pb.m_previous_ticks = index + 1 < runs.size( )
			                          ? ticks_from_centiseconds( runs[ index + 1 ]->m_score, default_interval_per_tick )
			                          : no_time;
			pb.m_set_at         = leaderboard::timestamp_seconds( runs[ index ]->m_timestamp );
			pb.m_board          = true;
			out.push_back( pb );
		}
	}

	void import_golds( const triggers::trigger_set_t& set, const char* map, const leaderboard::segment_t* segments,
	                   std::size_t count, std::vector< board_gold_t >& golds ) {
		if( !map || !segments || count == 0 )
			return;

		// a segment is the time from the split before, as the store's golds
		// count it for a run played here.
		std::array< split_t, max_store_splits > splits{ };
		const std::size_t matched = match_segments( set, segments, count, splits.data( ), max_store_splits );
		if( matched == 0 )
			return;

		// the segment to the finish is every one after the last split.
		std::int64_t total{ };

		for( std::size_t index = 0; index < count; ++index )
			total += segments[ index ].m_ticks;

		split_t finish{ };
		copy_text( finish.m_name, triggers::finish_name( set ) );
		finish.m_ticks = static_cast< std::int32_t >( total );

		std::array< split_t, max_run_segments > bests{ };
		const std::size_t best_count = run_segments( splits.data( ), matched, finish, bests.data( ), bests.size( ) );
		for( std::size_t index = 0; index < best_count; ++index ) {
			const split_t& split = bests[ index ];
			const auto     gold  = std::find_if( golds.begin( ), golds.end( ), [ & ]( const board_gold_t& known ) {
                return std::strcmp( known.m_map, map ) == 0 && std::strcmp( known.m_segment.m_name, split.m_name ) == 0;
            } );
			if( gold != golds.end( ) ) {
				gold->m_segment.m_ticks = std::min( gold->m_segment.m_ticks, split.m_ticks );
				continue;
			}

			board_gold_t added{ };
			copy_text( added.m_map, map );
			added.m_segment = split;
			golds.push_back( added );
		}
	}

	void format_import_summary( std::size_t pbs, std::size_t golds, std::size_t history, char* buffer,
	                            std::size_t size ) noexcept {
		if( !buffer || size == 0 )
			return;

		std::snprintf( buffer, size, "Imported from the boards: %u %s, %u %s and %u %s", static_cast< unsigned >( pbs ),
		               pbs == 1 ? "PB" : "PBs", static_cast< unsigned >( golds ), golds == 1 ? "gold" : "golds",
		               static_cast< unsigned >( history ), history == 1 ? "PB history entry" : "PB history entries" );
	}

	BoardImport::~BoardImport( ) {
		stop_loader( );
	}

	void BoardImport::start( const char* profile, const char* user_data, std::int64_t interval_ms ) {
		stop_loader( );
		m_state       = import_state_t::running;
		m_phase       = phase_t::scores;
		m_profile     = profile ? profile : "";
		m_user_data   = user_data ? user_data : "";
		m_interval_ms = interval_ms;
		m_next_at_ms  = 0;
		m_request     = invalid_board_request;
		m_maps.clear( );
		m_map_cursor = 0;
		m_changes.clear( );
		m_change_cursor = 0;
		m_pbs.clear( );
		m_history.clear( );
		m_golds.clear( );

		// the sets are read while the first requests are out; without a
		// folder (or a thread) there are none, and so no golds.
		for( triggers::trigger_set_t& set : m_sets )
			set = { };

		m_sets_ready.store( m_user_data.empty( ), std::memory_order_release );

		if( m_user_data.empty( ) )
			return;

		try {
			m_loader = std::thread{ [ this ] {
				std::string error;

				for( std::size_t index = 0; index < cm_map_count; ++index ) {
					if( !triggers::load_for_map( m_user_data.c_str( ), cm_maps[ index ].m_file, m_sets[ index ],
					                             error ) )
						m_sets[ index ] = { };
				}

				m_sets_ready.store( true, std::memory_order_release );
			} };
		} catch( const std::system_error& ) {
			m_sets_ready.store( true, std::memory_order_release );
		}
	}

	void BoardImport::cancel( Leaderboard* leaderboard ) {
		if( leaderboard && m_request != invalid_board_request )
			leaderboard->cancel( m_request );

		m_request = invalid_board_request;

		if( running( ) )
			m_state = import_state_t::idle;

		stop_loader( );
	}

	void BoardImport::stop_loader( ) {
		if( m_loader.joinable( ) )
			m_loader.join( );
	}

	void BoardImport::fail( ) {
		m_state   = import_state_t::failed;
		m_request = invalid_board_request;
		stop_loader( );
	}

	void BoardImport::next_chamber( ) {
		++m_map_cursor;
		m_changes.clear( );
		m_change_cursor = 0;
		m_phase         = m_map_cursor < m_maps.size( ) ? phase_t::changelog : phase_t::write;
	}

	void BoardImport::take( board_result_t& result ) {
		m_request = invalid_board_request;

		// a cached answer from when the boards were last reached is still
		// the player's data; anything else stops the import.
		if( result.m_status != board_status_t::ok && result.m_status != board_status_t::stale ) {
			fail( );
			return;
		}

		switch( m_phase ) {
		case phase_t::scores:
			import_pbs( result.m_scores, m_pbs );

			for( const board_pb_t& pb : m_pbs ) {
				const std::int32_t index = cm::map_index( pb.m_map );
				if( index >= 0 )
					m_maps.push_back( static_cast< std::size_t >( index ) );
			}

			std::sort( m_maps.begin( ), m_maps.end( ) );
			m_map_cursor = 0;
			m_phase      = m_maps.empty( ) ? phase_t::write : phase_t::changelog;

			return;
		case phase_t::changelog:
			m_changes = std::move( result.m_changes );
			import_history( cm_maps[ m_maps[ m_map_cursor ] ].m_file, m_changes, m_history );
			m_change_cursor = 0;
			m_phase         = phase_t::segments;

			return;
		case phase_t::segments: {
			const std::size_t map = m_maps[ m_map_cursor ];
			import_golds( m_sets[ map ], cm_maps[ map ].m_file, result.m_segments.data( ), result.m_segments.size( ),
			              m_golds );

			if( ++m_change_cursor >= m_changes.size( ) )
				next_chamber( );

			return;
		}
		default:
			return;
		}
	}

	import_state_t BoardImport::step( Leaderboard& leaderboard, Store& store, std::int64_t now_ms ) {
		if( !running( ) || m_request != invalid_board_request )
			return m_state;

		// a chamber whose set has no split rules (or no runs) asks for no
		// segments: nothing would match them.
		while( m_phase == phase_t::segments ) {
			if( !m_sets_ready.load( std::memory_order_acquire ) )
				return m_state;

			if( m_change_cursor < m_changes.size( ) && has_split_rules( m_sets[ m_maps[ m_map_cursor ] ] ) )
				break;

			next_chamber( );
		}

		if( m_phase == phase_t::write ) {
			store.import_board( timer::cm_category, m_pbs.data( ), m_pbs.size( ), m_history.data( ), m_history.size( ),
			                    m_golds.data( ), m_golds.size( ) );
			m_state = import_state_t::done;
			stop_loader( );

			return m_state;
		}

		if( now_ms < m_next_at_ms )
			return m_state;

		switch( m_phase ) {
		case phase_t::scores:
			m_request = leaderboard.request_scores( m_profile.c_str( ) );
			break;
		case phase_t::changelog:
			m_request = leaderboard.request_changelog( m_profile.c_str( ),
			                                           board_map_id( cm_maps[ m_maps[ m_map_cursor ] ].m_file ) );
			break;
		default:
			m_request = leaderboard.request_segments( m_changes[ m_change_cursor ].m_id );
			break;
		}

		if( m_request == invalid_board_request ) {
			fail( );
			return m_state;
		}

		m_next_at_ms = now_ms + m_interval_ms;
		return m_state;
	}
}

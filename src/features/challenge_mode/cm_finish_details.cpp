#include "cm_finish_screen.h"

#include "boards/boards.h"
#include "cm_model.h"
#include "display_format.h"
#include "elements/row_window.h"
#include "text.h"
#include "run/timer.h"
#include "render/ui_fonts.h"

#include <algorithm>
#include <cstdio>

namespace p2sr::cm {
	// the sparkline: the chamber's PB history, local and board PBs merged.
	void CmFinishScreen::build_spark( const cm_map_t& map ) {
		if( !m_sources.m_store )
			return;

		std::array< pb_t, max_history_sources >        local{ };
		std::array< pb_record_t, max_history_sources > from_board{ };
		std::array< pb_record_t, max_pb_bars + 1 >     merged{ };
		const board_source_t                           source = board( );
		const std::size_t local_count = m_sources.m_store->pb_history( map.m_file, timer::cm_category, local.data( ),
		                                                               local.size( ) );
		const std::size_t board_count = source.m_history ? source.m_history( source.m_context, map.m_file,
		                                                                     from_board.data( ), from_board.size( ) )
		                                                 : 0;
		std::size_t       records     = merge_history( local.data( ), local_count, from_board.data( ), board_count,
		                                               merged.data( ) + 1, merged.size( ) - 1 );

		// a new PB is the newest, whether or not the store has it yet.
		if( m_view.m_new_pb && ( records == 0 || merged[ 1 ].m_ticks != m_view.m_ticks ) ) {
			merged[ 0 ] = { m_view.m_ticks, 0, false, true };
			++records;
		}
		else {
			std::copy( merged.begin( ) + 1, merged.begin( ) + 1 + static_cast< std::ptrdiff_t >( records ),
			           merged.begin( ) );
		}

		m_spark_count = build_pb_bars( merged.data( ), records, m_spark.data( ), m_spark.size( ) );
		m_has_spark   = m_spark_count > 1;
		if( !m_has_spark )
			return;

		std::snprintf( m_spark_note, sizeof( m_spark_note ), "%u PBs \xC2\xB7 %s to %s",
		               static_cast< unsigned >( m_spark_count ), m_spark[ 0 ].m_time,
		               m_spark[ m_spark_count - 1 ].m_time );
	}

	// The result remains the finished chamber even while the player browses.
	void CmFinishScreen::build_board( bool refresh ) {
		const auto cursor = m_board_cursor;
		const bool keep   = refresh && m_total > 0;
		m_board_count     = 0;
		m_total           = 0;
		m_board_cursor    = 0;
		m_board_note[ 0 ] = '\0';
		m_has_board = m_has_pb = m_can_wr = false;

		if( !keep )
			m_first = 0;

		m_picking    = m_cursor >= 0 && m_cursor != m_current;
		m_board_coop = m_cursor >= 0 && coop_map( cm_maps[ m_cursor ].m_file );
		copy_text( m_picked, m_picking ? cm_maps[ m_cursor ].m_name : "" );

		if( board_tab( ) == finish_board_tab_t::splits ) {
			show_splits( );
			return;
		}

		if( const auto* entries = board_entries( ) )
			read_board( *entries );

		if( !m_has_board ) {
			m_avatars.release( );
			return;
		}

		if( keep ) {
			m_board_cursor = std::min( cursor, m_total - 1 );
			show_window( m_first );
		}
		else
			focus_place( m_start_wr || !m_has_pb ? 0 : m_list.m_own, false );
	}

	void CmFinishScreen::show_splits( ) {
		m_avatars.release( );
		m_spark_count = 0;
		m_has_spark   = false;

		if( m_current >= 0 )
			build_spark( cm_maps[ m_current ] );
	}

	const std::vector< leaderboard::board_entry_t >* CmFinishScreen::board_entries( ) {
		if( m_cursor < 0 || !m_sources.m_browser.m_board_panel || !m_sources.m_boards ) {
			copy_text( m_board_note, m_cursor < 0 ? "This chamber has no leaderboard." : "The boards are off." );
			return nullptr;
		}

		const char* map     = cm_maps[ m_cursor ].m_file;
		const auto& browser = m_sources.m_browser;
		m_panel             = { };
		browser.m_board_panel( browser.m_context, map, m_panel );
		copy_text( m_board_note, m_panel.m_note );

		const auto* entries = m_sources.m_boards->entries( map );
		if( entries && !entries->empty( ) )
			return entries;

		if( !m_board_note[ 0 ] )
			copy_text( m_board_note, m_panel.m_loading ? "Loading the board" : "No times on this board yet." );

		return nullptr;
	}

	void CmFinishScreen::read_board( const std::vector< leaderboard::board_entry_t >& entries ) {
		const char*     map = cm_maps[ m_cursor ].m_file;
		chamber_stats_t stats{ };
		m_pb = m_sources.m_store && m_sources.m_store->chamber( map, timer::cm_category, stats ) ? stats.m_pb_ticks
		                                                                                         : no_time;

		if( !m_picking ) {
			const auto pb = m_view.m_new_pb ? m_view.m_ticks : m_view.m_previous_pb;
			if( pb != no_time && ( m_pb == no_time || pb < m_pb ) )
				m_pb = pb;

			const auto first     = boards::entry_row( entries.front( ), 0 );
			m_view.m_board_known = true;
			copy_text( m_view.m_world_record, first.m_time );
		}

		m_can_wr         = true;
		m_cache_revision = m_sources.m_boards->revision( );
		build_finish_list( m_list, entries, m_sources.m_boards->profile( ), m_friends, m_pb, m_friends_only );

		m_has_pb = m_list.m_own >= 0;
		if( m_has_pb ) {
			const auto& own = m_list.m_places[ static_cast< std::size_t >( m_list.m_own ) ];
			m_pb            = own.m_ticks;

			if( !m_picking ) {
				m_run_rank = m_list.m_global_rank;
				display::format_rank( m_run_rank, m_view.m_rank, sizeof( m_view.m_rank ) );
			}
		}

		if( m_friends_only && !m_list.m_has_friends && !m_board_note[ 0 ] )
			copy_text( m_board_note, "No friends have a time on this board yet." );

		m_total     = static_cast< std::int32_t >( m_list.m_places.size( ) );
		m_has_board = m_total > 0;
	}

	void CmFinishScreen::show_window( std::int32_t first ) {
		if( !m_total || m_cursor < 0 )
			return;

		const auto* entries = m_sources.m_boards->entries( cm_maps[ m_cursor ].m_file );
		if( !entries || m_sources.m_boards->revision( ) != m_cache_revision )
			return;

		m_first       = std::clamp( first, 0, std::max( 0, m_total - m_capacity ) );
		m_board_count = static_cast< std::size_t >( std::min( m_total - m_first, m_capacity ) );
		std::array< std::uint64_t, AvatarCache::capacity > portraits{ };
		std::size_t                                        count{ };
		std::uint32_t                                      scripts{ };

		for( std::size_t i = 0; i < m_board_count; ++i ) {
			const auto  at    = m_first + static_cast< std::int32_t >( i );
			const auto& place = m_list.m_places[ static_cast< std::size_t >( at ) ];
			auto&       row   = m_board_rows[ row_window_slot( at, m_capacity ) ];
			row               = finish_row( place, *entries, m_pb );
			row.m_place       = at;

			if( row.m_you && !m_picking && m_view.m_new_pb && row.m_ticks == m_view.m_ticks && m_can_watch ) {
				row.m_run      = true;
				row.m_has_demo = true;
			}

			for( std::size_t side = 0; m_steam && row.m_coop && side < 2; ++side )
				row.m_friends[ side ] = row.m_ids[ side ] &&
				                        std::binary_search( m_friends.begin( ), m_friends.end( ), row.m_ids[ side ] );

			if( m_steam ) {
				if( !row.m_coop && row.m_profile && count < portraits.size( ) )
					portraits[ count++ ] = row.m_profile;

				for( std::size_t side = 0; row.m_coop && side < 2 && count < portraits.size( ); ++side )
					portraits[ count++ ] = row.m_ids[ side ];
			}

			if( row.m_coop )
				scripts |= missing_font_scripts( row.m_runners[ 0 ] ) | missing_font_scripts( row.m_runners[ 1 ] );
			else
				scripts |= missing_font_scripts( row.m_name );
		}

		load_fallback_fonts( scripts );
		m_avatars.request( portraits.data( ), count );
		show_avatars( );
	}

	void CmFinishScreen::show_avatars( ) {
		for( std::size_t i = 0; i < m_board_count; ++i ) {
			copy_text( m_board_rows[ i ].m_avatar, m_avatars.source( m_board_rows[ i ].m_profile ) );

			for( std::size_t side = 0; side < 2; ++side )
				copy_text( m_board_rows[ i ].m_avatars[ side ], m_avatars.source( m_board_rows[ i ].m_ids[ side ] ) );
		}
	}

	void CmFinishScreen::focus_place( std::int32_t index, bool nearest ) {
		if( index < 0 || index >= m_total )
			return;

		m_board_cursor = index;
		m_nearest      = nearest;
		++m_serial;

		if( !nearest || index < m_first || index >= m_first + static_cast< std::int32_t >( m_board_count ) )
			show_window( row_window_around( m_total, m_capacity, index ) );
	}

	void CmFinishScreen::jump_board( bool wr ) {
		if( wr ? !m_can_wr : !m_has_pb )
			return;

		m_column   = static_cast< std::int32_t >( finish_column_t::board );
		m_start_wr = wr;

		if( wr && m_friends_only ) {
			m_friends_only = false;
			build_board( );
		}
		else
			focus_place( wr ? 0 : m_list.m_own, false );

		publish( );
	}

	void CmFinishScreen::toggle_friends( ) {
		if( !m_steam ) {
			notice( "Steam friends are unavailable" );
			return;
		}

		m_column       = static_cast< std::int32_t >( finish_column_t::board );
		m_friends_only = !m_friends_only;
		if( m_friends_only )
			m_start_wr = false;

		build_board( );
		publish( );
	}
}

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

// the finish screen's board column: the leaderboard or the splits and the PB
// history, for the chamber the cursor is on.
namespace p2sr::cm {
	// the sparkline: the chamber's PB history, local and board PBs merged.
	void CmFinishScreen::build_spark( const cm_map_t& map ) {
		if( !m_sources.m_store )
			return;

		// the PBs of this computer and of the boards.
		std::array< pb_t, max_history_sources >        local{ };
		std::array< pb_record_t, max_history_sources > from_board{ };
		const board_source_t                           source = board( );

		const std::size_t local_count = m_sources.m_store->pb_history( map.m_file, timer::cm_category, local.data( ),
		                                                               local.size( ) );
		std::size_t       board_count{ };

		if( source.m_history )
			board_count = source.m_history( source.m_context, map.m_file, from_board.data( ), from_board.size( ) );

		// merge them, leaving room in front.
		std::array< pb_record_t, max_pb_bars + 1 > merged{ };

		std::size_t records = merge_history( local.data( ), local_count, from_board.data( ), board_count,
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

		// draw them, when there is a history to show.
		m_spark_count = build_pb_bars( merged.data( ), records, m_spark.data( ), m_spark.size( ) );
		m_has_spark   = m_spark_count > 1;
		if( !m_has_spark )
			return;

		std::snprintf( m_spark_note, sizeof( m_spark_note ), "%u PBs \xC2\xB7 %s to %s",
		               static_cast< unsigned >( m_spark_count ), m_spark[ 0 ].m_time,
		               m_spark[ m_spark_count - 1 ].m_time );
	}

	// starts the column over for the chamber the cursor is on; refresh keeps the
	// place the player looks at.
	void CmFinishScreen::build_board( bool refresh ) {
		const std::int32_t cursor = m_board_cursor;
		const bool         keep   = refresh && m_total > 0;

		// nothing is known until the board is read.
		m_board_count     = 0;
		m_total           = 0;
		m_board_cursor    = 0;
		m_board_note[ 0 ] = '\0';
		m_has_board       = false;
		m_has_pb          = false;
		m_can_wr          = false;

		if( !keep )
			m_first = 0;

		// is it another chamber than the one just run?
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

		// stay where the player was, else open at their place or at the WR.
		if( keep ) {
			m_board_cursor = std::min( cursor, m_total - 1 );
			show_window( m_first );
		}
		else
			focus_place( m_start_wr || !m_has_pb ? 0 : m_list.m_own, false );
	}

	// the splits are the finished run's, with its chamber's PB history under them.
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

		// ask for the board, which also says how fresh it is. unlike the browser's panel it names no compared run, so
		// none is fetched.
		const char* map = cm_maps[ m_cursor ].m_file;
		m_panel         = { };
		m_sources.m_boards->panel( map, m_panel );
		copy_text( m_board_note, m_panel.m_note );

		const auto* entries = m_sources.m_boards->entries( map );
		if( entries && !entries->empty( ) )
			return entries;

		// nothing to show: say why.
		if( !m_board_note[ 0 ] )
			copy_text( m_board_note, m_panel.m_loading ? "Loading the board\xE2\x80\xA6" : "No times on this board yet." );

		return nullptr;
	}

	void CmFinishScreen::read_board( const std::vector< leaderboard::board_entry_t >& entries ) {
		// the PB on this chamber.
		const char*     map = cm_maps[ m_cursor ].m_file;
		chamber_stats_t stats{ };
		const bool      stored = m_sources.m_store && m_sources.m_store->chamber( map, timer::cm_category, stats );
		m_pb                   = stored ? stats.m_pb_ticks : no_time;

		if( !m_picking ) {
			// the store may not have this run yet.
			const auto pb = m_view.m_new_pb ? m_view.m_ticks : m_view.m_previous_pb;
			if( pb != no_time && ( m_pb == no_time || pb < m_pb ) )
				m_pb = pb;

			// the summary shows this board's WR.
			const auto first     = boards::entry_row( entries.front( ), 0 );
			m_view.m_board_known = true;
			copy_text( m_view.m_world_record, first.m_time );
		}

		// put the player's own time in its place.
		m_can_wr         = true;
		m_cache_revision = m_sources.m_boards->revision( );
		build_finish_list( m_list, entries, m_sources.m_boards->profile( ), m_friends, m_pb, m_friends_only );

		m_has_pb = m_list.m_own >= 0;
		if( m_has_pb ) {
			const auto& own = m_list.m_places[ static_cast< std::size_t >( m_list.m_own ) ];
			m_pb            = own.m_ticks;

			// the summary shows their rank too.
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

	// fills the rows in view from first on.
	void CmFinishScreen::show_window( std::int32_t first ) {
		if( !m_total || m_cursor < 0 )
			return;

		// the list was built from an older answer: refresh_boards builds it again.
		const auto* entries = m_sources.m_boards->entries( cm_maps[ m_cursor ].m_file );
		if( !entries || m_sources.m_boards->revision( ) != m_cache_revision )
			return;

		m_first       = std::clamp( first, 0, std::max( 0, m_total - m_capacity ) );
		m_board_count = static_cast< std::size_t >( std::min( m_total - m_first, m_capacity ) );

		// the rows, and the pictures and letters they need.
		std::array< std::uint64_t, AvatarCache::capacity > portraits{ };
		std::size_t                                        count{ };
		std::uint32_t                                      scripts{ };

		// the run the timer's splits compare against.
		const std::int32_t compared = m_sources.m_boards->compared_place( cm_maps[ m_cursor ].m_file, m_raced );

		// did the run just set this PB? its demo is on this computer.
		const bool new_pb_here = m_view.m_new_pb && m_can_watch && !m_picking;

		for( std::size_t i = 0; i < m_board_count; ++i ) {
			const auto  at    = m_first + static_cast< std::int32_t >( i );
			const auto& place = m_list.m_places[ static_cast< std::size_t >( at ) ];
			auto&       row   = m_board_rows[ row_window_slot( at, m_capacity ) ];

			row         = finish_row( place, *entries, m_pb );
			row.m_place = at;

			row.m_can_compare = m_sources.m_browser.m_compare_run && row.m_entry >= 0;
			row.m_compared    = row.m_can_compare && row.m_entry == compared;

			// the row of that run.
			if( new_pb_here && row.m_you && row.m_ticks == m_view.m_ticks ) {
				row.m_run      = true;
				row.m_has_demo = true;
			}

			// a coop run's friends.
			for( std::size_t side = 0; m_steam && row.m_coop && side < 2; ++side ) {
				const std::uint64_t id = row.m_ids[ side ];
				row.m_friends[ side ]  = id && std::binary_search( m_friends.begin( ), m_friends.end( ), id );
			}

			// whose pictures to load.
			if( m_steam ) {
				if( !row.m_coop && row.m_profile && count < portraits.size( ) )
					portraits[ count++ ] = row.m_profile;

				for( std::size_t side = 0; row.m_coop && side < 2 && count < portraits.size( ); ++side )
					portraits[ count++ ] = row.m_ids[ side ];
			}

			// which alphabets the names are in.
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

	// moves the cursor to a place; nearest scrolls only as far as needed.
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

		focus( finish_column_t::board );
		m_start_wr = wr;

		// the WR may be nobody's friend, so it is shown on the whole board.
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

		focus( finish_column_t::board );
		m_friends_only = !m_friends_only;

		if( m_friends_only )
			m_start_wr = false;

		build_board( );
		publish( );
	}
}

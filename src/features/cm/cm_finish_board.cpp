#include "cm_finish_board.h"

#include "display_format.h"
#include "text.h"
#include "timer/timer.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>

namespace p2sr::cm {
	namespace {
		// a bar's height in percent of the sparkline's: the fastest time is the shortest.
		constexpr std::int32_t bar_least = 20;
		constexpr std::int32_t bar_most  = 100;

		finish_board_row_t make_row( const boards::board_row_t& row, std::int32_t place ) noexcept {
			finish_board_row_t out{ };
			out.m_row = row.m_row;
			display::format_rank( place, out.m_rank, sizeof( out.m_rank ) );
			copy_text( out.m_name, row.m_name );
			copy_text( out.m_time, row.m_time );
			out.m_you        = row.m_you;
			out.m_gap_before = row.m_gap_before;
			out.m_has_demo   = row.m_has_demo[ 0 ] || row.m_has_demo[ 1 ];
			out.m_runner     = row.m_has_demo[ 0 ] ? 0 : 1;
			out.m_coop       = row.m_coop;
			out.m_roles      = row.m_roles;
			for( std::size_t runner = 0; runner < 2; ++runner ) {
				copy_text( out.m_runners[ runner ], row.m_runners[ runner ] );
				out.m_ids[ runner ]             = row.m_ids[ runner ];
				out.m_has_runner_demo[ runner ] = row.m_has_demo[ runner ];
			}
			return out;
		}
	}

	std::size_t build_top_rows( const boards::board_panel_t& panel, finish_board_row_t* rows, std::size_t capacity ) noexcept {
		std::size_t count{ };
		for( std::size_t index = 0; index < panel.m_count && count < capacity; ++index ) {
			const boards::board_row_t& row = panel.m_rows[ index ];
			if( row.m_entry >= static_cast< std::int32_t >( boards::top_rows ) )
				break;

			rows[ count++ ] = make_row( row, row.m_place );
		}

		return count;
	}

	std::size_t build_around_rows( const boards::board_panel_t& panel, std::int32_t ticks, bool replaces_own, finish_board_row_t* rows, std::size_t capacity, std::int32_t& rank ) noexcept {
		rank = 0;
		if( !rows || capacity == 0 )
			return 0;

		// the places that stay: the player's old one gives way to a new time.
		std::array< std::size_t, boards::max_panel_rows > kept{ };
		std::size_t                                       count{ };
		std::int32_t                                      own_place{ };
		bool                                              gaps{ };
		for( std::size_t index = 0; index < panel.m_count; ++index ) {
			const boards::board_row_t& row = panel.m_rows[ index ];
			gaps                           = gaps || row.m_gap_before;
			if( replaces_own && row.m_you )
				own_place = row.m_place;
			else
				kept[ count++ ] = index;
		}
		const auto at = [ & ]( std::size_t position ) -> const boards::board_row_t& {
			return panel.m_rows[ kept[ position ] ];
		};

		// the run goes before the first slower time; equal times stay ahead of it.
		std::size_t position = count;
		for( std::size_t index = 0; index < count; ++index ) {
			if( at( index ).m_ticks > ticks ) {
				position = index;
				break;
			}
		}

		// its place is the one it takes from that row, when the rows reach it.
		const bool whole = !gaps && panel.m_count < boards::top_rows;
		if( position < count && !at( position ).m_gap_before )
			rank = at( position ).m_place - ( own_place > 0 && at( position ).m_place > own_place ? 1 : 0 );
		else if( position == count && whole )
			rank = count > 0 ? at( count - 1 ).m_place + 1 : 1;

		// the neighbours, not across a gap in the board's places.
		std::size_t first = position;
		while( first > 0 && position - first < finish_around_each && !( first < count && at( first ).m_gap_before ) )
			--first;
		std::size_t last = position;
		while( last < count && last - position < finish_around_each && ( last == position || !at( last ).m_gap_before ) )
			++last;

		std::size_t built{ };
		const auto  add_run = [ & ]( ) {
            if( built >= capacity )
                return;

            finish_board_row_t& out = rows[ built++ ];
            out                     = { };
            out.m_row               = -1;
            display::format_rank( rank, out.m_rank, sizeof( out.m_rank ) );
            copy_text( out.m_name, "This run" );
            timer::format_time( ticks, out.m_time, sizeof( out.m_time ) );
            out.m_you = true;
            out.m_run = true;
		};
		for( std::size_t index = first; index < last && built < capacity; ++index ) {
			if( index == position )
				add_run( );
			const boards::board_row_t& row = at( index );
			// the places the run pushed down; the old own place's below it stay.
			const bool pushed = index >= position && ( own_place == 0 || row.m_place < own_place );
			rows[ built ]     = make_row( row, row.m_place + ( pushed ? 1 : 0 ) );
			if( built == 0 )
				rows[ built ].m_gap_before = false;
			++built;
		}
		if( last == position )
			add_run( );

		return built;
	}

	std::size_t build_pb_bars( const pb_record_t* records, std::size_t count, finish_bar_t* bars, std::size_t capacity ) noexcept {
		const std::size_t shown = std::min( { count, capacity, max_pb_bars } );
		if( !records || !bars || shown == 0 )
			return 0;

		std::int32_t fastest = records[ 0 ].m_ticks;
		std::int32_t slowest = records[ 0 ].m_ticks;
		for( std::size_t index = 1; index < shown; ++index ) {
			fastest = std::min( fastest, records[ index ].m_ticks );
			slowest = std::max( slowest, records[ index ].m_ticks );
		}

		// oldest first, so the history reads left to right.
		for( std::size_t bar = 0; bar < shown; ++bar ) {
			const std::int32_t ticks = records[ shown - 1 - bar ].m_ticks;
			const double       share = slowest > fastest ? static_cast< double >( ticks - fastest ) / static_cast< double >( slowest - fastest ) : 1.0;
			bars[ bar ].m_height     = bar_least + static_cast< std::int32_t >( std::lround( share * ( bar_most - bar_least ) ) );
			bars[ bar ].m_pb         = bar + 1 == shown;
			timer::format_time( ticks, bars[ bar ].m_time, sizeof( bars[ bar ].m_time ) );
		}

		return shown;
	}
}

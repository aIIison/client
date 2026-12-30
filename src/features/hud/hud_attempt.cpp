#include "hud_attempt.h"

#include "client.h"
#include "display_format.h"
#include "run/attempts.h"
#include "run/timer.h"
#include "text.h"

#include <cstdio>
#include <cstring>

namespace p2sr::hud {
	std::size_t reset_rows( const attempts::attempt_counts_t& counts, const split_t* splits, std::size_t split_count,
	                        reset_row_t* rows, std::size_t capacity ) noexcept {
		if( !rows || ( !splits && split_count ) )
			return 0;

		// how many segments had a reset? the last of those ends the list.
		std::size_t used = counts.m_resets.size( );
		while( used > 0 && counts.m_resets[ used - 1 ] == 0 )
			--used;

		// without splits and without a reset past one, there is one segment.
		if( split_count == 0 && used <= 1 )
			return 0;

		// a row for each segment with resets.
		std::size_t count{ };
		for( std::size_t segment = 0; segment < used && count < capacity; ++segment ) {
			if( counts.m_resets[ segment ] == 0 )
				continue;

			reset_row_t& row = rows[ count++ ];

			// named after the split it leads to.
			if( segment < split_count )
				copy_text( row.m_name, splits[ segment ].m_name );
			else if( segment == split_count && split_count > 0 )
				copy_text( row.m_name, "End" );
			else
				std::snprintf( row.m_name, sizeof( row.m_name ), "Segment %u", static_cast< unsigned >( segment + 1 ) );

			row.m_count = static_cast< std::int32_t >( counts.m_resets[ segment ] );
		}

		return count;
	}

	std::size_t format_finished( const attempts::attempt_counts_t& counts, char* buffer, std::size_t size ) noexcept {
		if( !buffer || size == 0 )
			return 0;

		// no attempt yet.
		if( counts.m_attempts == 0 ) {
			copy_text( buffer, size, display::missing_text );
			return std::strlen( buffer );
		}

		char finished[ 32 ];
		display::format_part( counts.m_finished, counts.m_attempts, finished, sizeof( finished ) );

		// a cut number would be a wrong one.
		const std::size_t length = std::strlen( finished );
		if( length >= size ) {
			buffer[ 0 ] = '\0';
			return 0;
		}

		copy_text( buffer, size, finished );
		return length;
	}

	AttemptElement::AttemptElement( ) : HudElement{ "attempt", "Attempt" } {
		place( anchor_t::bottom_right, -margin_x, -margin_y );
		placed_before( 0.825f, 0.7f );
		off_by_default( );
		hidden_in( layout_id_t::fullgame );

		option( on( "number", "Attempt number" ) );
		option( on( "session_best", "Session best" ) );
		option( on( "finished", "Finished" ) );
		option( on( "resets", "Resets" ) );
		option( on( "segments", "Reset segments" ) );

		value( "attempt", m_attempt );
		value( "session_best", m_session_best );
		value( "finished", m_finished );
		value( "resets", m_resets );

		const ui_field_t fields[]{
		    { "name", ui_value_t::text, offsetof( reset_row_t, m_name ), sizeof( reset_row_t::m_name ) },
		    { "count", ui_value_t::integer, offsetof( reset_row_t, m_count ), 0 },
		};
		rows( "reset_rows", fields, m_rows, m_row_count );
	}

	void AttemptElement::update( const hud_frame_t& frame ) {
		// the numbers change only when an attempt is counted. practice's never mix into a run's.
		const std::uint32_t revision = get< attempts::SessionStats >( ).revision( );
		if( !fresh( ) && !m_level_new && revision == m_revision && frame.m_practice == m_practice )
			return;

		m_level_new = false;
		m_revision  = revision;
		m_practice  = frame.m_practice;
		read_session( );

		// the editor shows resets even without any.
		if( frame.m_editing && m_row_count == 0 ) {
			m_rows[ 0 ] = { "Entry", 2 };
			m_rows[ 1 ] = { "Button", 1 };
			m_row_count = 2;
		}
	}

	void AttemptElement::read_session( ) {
		const timer::Timer& timer = get< timer::Timer >( );
		const char* const   map   = timer.map( );
		m_row_count               = 0;

		if( !map[ 0 ] )
			return;

		// the attempt number counts every attempt in this chamber.
		chamber_stats_t stats{ };
		store( ).chamber( map, timer::cm_category, stats );
		m_attempt = static_cast< std::int32_t >( stats.m_attempts ) + 1;

		// this session in the current mode.
		const attempts::chamber_session_t* const found   = get< attempts::SessionStats >( ).chamber( map, m_practice );
		const attempts::chamber_session_t        session = found ? *found : attempts::chamber_session_t{ };
		const attempts::attempt_counts_t&        counts  = session.m_counts;

		display::format_time( session.m_best_ticks, m_session_best, sizeof( m_session_best ),
		                      timer.interval_per_tick( ) );
		format_finished( counts, m_finished, sizeof( m_finished ) );
		m_resets = static_cast< std::int32_t >( counts.m_attempts - counts.m_finished );

		// the PB's splits name the segments.
		std::array< split_t, max_store_splits > splits{ };

		const std::size_t split_count = store( ).pb_splits( map, timer::cm_category, splits.data( ), splits.size( ) );
		m_row_count                   = hud::reset_rows( counts, splits.data( ), split_count, m_rows.data( ), m_rows.size( ) );
	}
}

#include "hud_elements.h"

#include "display_format.h"
#include "text.h"

#include <cstdio>
#include <cstring>
#include <iterator>

// the HUD's attempt element: this chamber's attempt number, and the session's best, finished
// attempts and resets.
namespace p2sr::hud {
	namespace {
		constexpr option_t attempt_table[]{
		    on( "number", "Attempt number" ),
		    on( "session_best", "Session best" ),
		    on( "finished", "Finished" ),
		    on( "resets", "Resets" ),
		    on( "segments", "Reset segments" ),
		};
	}

	const option_table_t attempt_options{ attempt_table, std::size( attempt_table ) };

	std::size_t reset_rows( const attempts::attempt_counts_t& counts, const split_t* splits, std::size_t split_count,
	                        reset_row_t* rows, std::size_t capacity ) noexcept {
		if( !rows || ( !splits && split_count ) )
			return 0;

		// how many segments had a reset? the last of those ends the list.
		// without splits and without a reset past one, there is one segment.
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

		// "·" is U+00B7.
		char finished[ 32 ];
		char share[ 8 ];
		display::format_count( counts.m_finished, counts.m_attempts, finished, sizeof( finished ) );
		display::format_share( counts.m_finished, counts.m_attempts, share, sizeof( share ) );

		const int written = std::snprintf( buffer, size, "%s \xC2\xB7 %s", finished, share );
		if( written < 0 || static_cast< std::size_t >( written ) >= size ) {
			buffer[ 0 ] = '\0';
			return 0;
		}

		return static_cast< std::size_t >( written );
	}

	void Hud::bind_attempt( model_binder_t& bind ) {
		const ui_field_t reset_fields[]{
		    { "name", ui_value_t::text, offsetof( reset_row_t, m_name ), sizeof( reset_row_t::m_name ) },
		    { "count", ui_value_t::integer, offsetof( reset_row_t, m_count ), 0 },
		};

		bind.value( "attempt", m_attempt );
		bind.value( "session_best", m_session_best );
		bind.value( "finished", m_finished );
		bind.value( "resets", m_resets );
		bind.list( "reset_rows", reset_fields, m_reset_rows.data( ), m_reset_row_count );
	}

	void Hud::refresh_attempts( ) {
		const attempts::SessionStats* session = m_sources.m_attempts;

		// what is shown is as new as the session.
		if( session )
			m_attempts_revision = session->revision( );

		if( !m_sources.m_timer || !m_sources.m_timer->map( )[ 0 ] )
			return;

		// the attempt number counts every attempt in this chamber, and the
		// PB's splits name the segments.
		const char*                             map = m_sources.m_timer->map( );
		std::array< split_t, max_store_splits > splits{ };
		std::size_t                             split_count{ };

		if( Store* store = m_sources.m_store ) {
			chamber_stats_t stats{ };
			store->chamber( map, timer::cm_category, stats );
			m_attempt   = static_cast< std::int32_t >( stats.m_attempts ) + 1;
			split_count = store->pb_splits( map, timer::cm_category, splits.data( ), splits.size( ) );
		}

		// this session in the current mode; practice never mixes into run.
		const attempts::chamber_session_t  none{ };
		const attempts::chamber_session_t* found   = session ? session->chamber( map, m_practice_mode ) : nullptr;
		const attempts::chamber_session_t& chamber = found ? *found : none;
		const attempts::attempt_counts_t&  counts  = chamber.m_counts;
		display::format_time( chamber.m_best_ticks, m_session_best, sizeof( m_session_best ),
		                      m_sources.m_timer->interval_per_tick( ) );
		format_finished( counts, m_finished, sizeof( m_finished ) );
		m_resets          = static_cast< std::int32_t >( counts.m_attempts - counts.m_finished );
		m_reset_row_count = hud::reset_rows( counts, splits.data( ), split_count, m_reset_rows.data( ),
		                                     m_reset_rows.size( ) );

		// show it all.
		if( m_model != invalid_model ) {
			push( "attempt" );
			push( "session_best" );
			push( "finished" );
			push( "resets" );
			push( "reset_rows" );
		}
	}

	void Hud::preview_attempt( ) {
		if( m_reset_row_count != 0 )
			return;

		m_reset_rows[ 0 ] = { "Entry", 2 };
		m_reset_rows[ 1 ] = { "Button", 1 };
		m_reset_row_count = 2;
	}
}

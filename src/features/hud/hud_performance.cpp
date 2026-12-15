#include "hud_performance.h"

#include "graph_element.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <functional>

namespace p2sr::hud {
	namespace {
		// the slowest 1% of max_frames, rounded up.
		constexpr std::size_t max_low_frames{ ( max_frames + 99 ) / 100 };

		constexpr double column_seconds{ 1.0 / static_cast< double >( graph_columns_per_second ) };

		float rate( double seconds ) noexcept {
			return seconds > 0.0 ? static_cast< float >( 1.0 / seconds ) : 0.0f;
		}

		// the numbers' order in Performance::m_numbers, and their decimal places.
		constexpr std::size_t number_count{ perf_number_count };
		constexpr std::size_t number_decimals[ number_count ]{ 0, 2, 0, 0, 0 };
	}

	frame_stats_t frame_stats( const frame_ring_t& frames, double average_window, double stats_window ) noexcept {
		frame_stats_t stats{ };
		if( frames.count( ) == 0 )
			return stats;

		// newest first: the average's frames, then the stats window's.
		double      average_sum{ }, stats_sum{ };
		std::size_t average_count{ }, stats_count{ };
		float       slowest{ }, fastest{ };
		for( std::size_t age = 0; age < frames.count( ) && stats_sum < stats_window; ++age ) {
			const float seconds = frames.newest( age );
			if( average_sum < average_window ) {
				average_sum += seconds;
				++average_count;
			}
			stats_sum += seconds;
			slowest = stats_count ? std::max( slowest, seconds ) : seconds;
			fastest = stats_count ? std::min( fastest, seconds ) : seconds;
			++stats_count;
		}

		// the slowest 1%: a min-heap of the longest frames seen, its top the
		// shortest of them, replaced by any frame longer than it.
		const std::size_t                   low_count = std::max< std::size_t >( 1, stats_count / 100 );
		std::array< float, max_low_frames > longest{ };
		std::size_t                         kept{ };
		for( std::size_t age = 0; age < stats_count; ++age ) {
			const float seconds = frames.newest( age );
			if( kept < low_count ) {
				longest[ kept++ ] = seconds;
				std::push_heap( longest.begin( ), longest.begin( ) + kept, std::greater< float >( ) );
			} else if( seconds > longest[ 0 ] ) {
				std::pop_heap( longest.begin( ), longest.begin( ) + kept, std::greater< float >( ) );
				longest[ kept - 1 ] = seconds;
				std::push_heap( longest.begin( ), longest.begin( ) + kept, std::greater< float >( ) );
			}
		}
		double low_sum{ };
		for( std::size_t index = 0; index < kept; ++index )
			low_sum += longest[ index ];

		stats.m_known    = true;
		stats.m_fps      = rate( average_sum / static_cast< double >( average_count ) );
		stats.m_frame_ms = static_cast< float >( average_sum * 1000.0 / static_cast< double >( average_count ) );
		stats.m_low_fps  = rate( low_sum / static_cast< double >( kept ) );
		stats.m_min_fps  = rate( slowest );
		stats.m_max_fps  = rate( fastest );
		return stats;
	}

	bool GraphColumns::add( float seconds ) noexcept {
		m_sum += seconds;
		++m_count;
		m_slowest = std::max( m_slowest, seconds );
		m_elapsed += seconds;

		// a frame longer than a column fills every column it covers, the
		// whole graph at most.
		bool        completed{ };
		std::size_t added{ };
		while( m_elapsed >= column_seconds && added < max_graph_columns ) {
			const graph_column_t column = m_count ? graph_column_t{ m_slowest, static_cast< float >( m_sum / static_cast< double >( m_count ) ) } : graph_column_t{ seconds, seconds };
			m_columns.push( column );
			m_elapsed -= column_seconds;
			m_sum     = 0.0;
			m_count   = 0;
			m_slowest = 0.0f;
			completed = true;
			++added;
		}
		if( m_elapsed >= column_seconds )
			m_elapsed = 0.0;

		return completed;
	}

	void GraphColumns::clear( ) noexcept {
		m_columns.clear( );
		m_elapsed = 0.0;
		m_sum     = 0.0;
		m_count   = 0;
		m_slowest = 0.0f;
	}

	void graph_points( const column_ring_t& columns, std::size_t shown, graph_kind_t kind, float top, char* out, std::size_t size ) noexcept {
		if( !out || size == 0 )
			return;

		shown = std::min( { shown, size - 1, max_graph_columns } );
		for( std::size_t index = 0; index < shown; ++index ) {
			const std::size_t age = shown - 1 - index;
			if( age >= columns.count( ) || !( top > 0.0f ) ) {
				out[ index ] = graph_no_point;
				continue;
			}

			const graph_column_t& column = columns.newest( age );
			const float           value  = kind == graph_kind_t::frame_time ? column.m_slowest * 1000.0f : rate( column.m_average );
			out[ index ]                 = graph_point( value / top );
		}
		out[ shown ] = '\0';
	}

	void Performance::clear( ) noexcept {
		m_frames.clear( );
		m_columns.clear( );
		m_since_refresh = 0.0;
		m_narrow_at     = 0.0;
	}

	std::uint32_t Performance::frame( float seconds, const perf_view_t& view, bool all ) noexcept {
		if( !( seconds > 0.0f ) || !std::isfinite( seconds ) )
			return 0;

		m_frames.push( seconds );
		m_clock += seconds;
		std::uint32_t changed = m_columns.add( seconds ) ? graphs( view, all ) : 0;
		m_since_refresh += seconds;
		if( m_since_refresh >= perf_refresh_seconds ) {
			m_since_refresh = 0.0;
			changed |= numbers( view, all, false );
		}

		// a width held for a shorter number narrows once its hold is over.
		if( m_narrow_at != 0.0 && m_clock >= m_narrow_at )
			fit( 0, false );

		return changed;
	}

	std::uint32_t Performance::refresh( const perf_view_t& view, bool all ) noexcept {
		return numbers( view, all, true ) | graphs( view, all );
	}

	std::uint32_t Performance::take_widths( ) noexcept {
		const std::uint32_t widths = m_widths;
		m_widths                   = 0;
		return widths;
	}

	void Performance::fit( std::uint32_t changed, bool at_once ) noexcept {
		// the min / max pair fits as one text, "28 / 75", in min's fit.
		constexpr perf_value_t fitted[]{ perf_value_t::fps, perf_value_t::frame_time, perf_value_t::low, perf_value_t::min };
		const std::size_t      pair = text_length( m_numbers[ static_cast< std::size_t >( perf_value_t::min ) ].m_text ) + 3 +
		                         text_length( m_numbers[ static_cast< std::size_t >( perf_value_t::max ) ].m_text );
		m_narrow_at = 0.0;
		for( const perf_value_t value : fitted ) {
			readout_axis_t& number = m_numbers[ static_cast< std::size_t >( value ) ];
			const bool      text   = value == perf_value_t::min ? ( changed & ( perf_bit( perf_value_t::min ) | perf_bit( perf_value_t::max ) ) ) != 0 : ( changed & perf_bit( value ) ) != 0;
			const bool      moved  = text ? fit_length( number.m_fit, value == perf_value_t::min ? pair : text_length( number.m_text ), m_clock, at_once ) : settle_fit( number.m_fit, m_clock );
			if( moved )
				m_widths |= perf_bit( value );
			m_narrow_at = next_narrowing( m_narrow_at, number.m_fit );
		}
	}

	std::uint32_t Performance::numbers( const perf_view_t& view, bool all, bool at_once ) noexcept {
		const bool shown[ number_count ]{ view.m_fps, view.m_frame_time, view.m_low, view.m_min_max, view.m_min_max };
		bool       any = all;
		for( const bool part : shown )
			any = any || part;
		if( !any )
			return 0;

		const frame_stats_t stats      = frame_stats( m_frames );
		const auto          shown_rate = []( float fps ) {
            return std::min< float >( fps, max_shown_fps );
		};
		const float   values[ number_count ]{ shown_rate( stats.m_fps ), stats.m_frame_ms, shown_rate( stats.m_low_fps ), shown_rate( stats.m_min_fps ), shown_rate( stats.m_max_fps ) };
		std::uint32_t changed{ };
		for( std::size_t number = 0; number < number_count; ++number ) {
			if( ( all || shown[ number ] ) && read_axis( m_numbers[ number ], values[ number ], stats.m_known, number_decimals[ number ], false ) ) {
				++m_formats;
				changed |= 1u << number;
			}
		}
		if( changed || at_once )
			fit( at_once ? perf_bit( perf_value_t::fps ) | perf_bit( perf_value_t::frame_time ) | perf_bit( perf_value_t::low ) | perf_bit( perf_value_t::min ) : changed, at_once );

		return changed;
	}

	std::uint32_t Performance::graphs( const perf_view_t& view, bool all ) noexcept {
		const std::size_t shown = static_cast< std::size_t >( std::clamp( view.m_graph_seconds, min_graph_seconds, max_graph_seconds ) ) * graph_columns_per_second;
		std::uint32_t     changed{ };
		const auto        write = [ & ]( bool show, graph_kind_t kind, float top, char* graph, perf_value_t value ) {
            if( !all && !show )
                return;
            char points[ max_graph_columns + 1 ];
            graph_points( m_columns.columns( ), shown, kind, top, points, sizeof( points ) );
            if( std::strcmp( points, graph ) == 0 )
                return;
            std::memcpy( graph, points, sizeof( points ) );
            changed |= perf_bit( value );
		};
		write( view.m_frame_graph, graph_kind_t::frame_time, static_cast< float >( view.m_graph_ms ), m_frame_graph, perf_value_t::frame_graph );
		write( view.m_fps_graph, graph_kind_t::fps, static_cast< float >( view.m_graph_fps ), m_fps_graph, perf_value_t::fps_graph );
		return changed;
	}

	const char* Performance::text( perf_value_t value ) const noexcept {
		const auto index = static_cast< std::size_t >( value );
		if( index < number_count )
			return m_numbers[ index ].m_text;
		return value == perf_value_t::frame_graph ? m_frame_graph : value == perf_value_t::fps_graph ? m_fps_graph
		                                                                                             : "";
	}

	char* Performance::buffer( perf_value_t value ) noexcept {
		return capacity( value ) ? const_cast< char* >( static_cast< const Performance* >( this )->text( value ) ) : nullptr;
	}

	std::size_t Performance::capacity( perf_value_t value ) const noexcept {
		const auto index = static_cast< std::size_t >( value );
		if( index < number_count )
			return sizeof( readout_axis_t::m_text );
		return value == perf_value_t::frame_graph || value == perf_value_t::fps_graph ? max_graph_columns + 1 : 0;
	}
}

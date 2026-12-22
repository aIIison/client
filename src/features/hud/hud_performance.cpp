#include "hud_performance.h"

#include "elements/graph_element.h"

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

		// the numbers' order in perf_row_t::m_numbers, and their decimal places.
		constexpr std::size_t number_count{ perf_number_count };
		constexpr std::size_t number_decimals[ number_count ]{ 0, 2, 0, 0, 0, 1, 1, 1 };

		// the largest share of max_frames values: a min-heap of them, its
		// top the smallest, replaced by any value larger than it.
		struct largest_t {
			std::array< float, max_low_frames > m_values{ };
			std::size_t                         m_kept{ };

			void add( float value, std::size_t keep ) noexcept {
				if( m_kept < keep ) {
					m_values[ m_kept++ ] = value;
					std::push_heap( m_values.begin( ), m_values.begin( ) + m_kept, std::greater< float >( ) );
				} else if( value > m_values[ 0 ] ) {
					std::pop_heap( m_values.begin( ), m_values.begin( ) + m_kept, std::greater< float >( ) );
					m_values[ m_kept - 1 ] = value;
					std::push_heap( m_values.begin( ), m_values.begin( ) + m_kept, std::greater< float >( ) );
				}
			}
		};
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

		// the slowest 1%: the longest frames.
		const std::size_t low_count = std::max< std::size_t >( 1, stats_count / 100 );
		largest_t         longest;
		for( std::size_t age = 0; age < stats_count; ++age )
			longest.add( frames.newest( age ), low_count );
		double low_sum{ };
		for( std::size_t index = 0; index < longest.m_kept; ++index )
			low_sum += longest.m_values[ index ];

		stats.m_known    = true;
		stats.m_fps      = rate( average_sum / static_cast< double >( average_count ) );
		stats.m_frame_ms = static_cast< float >( average_sum * 1000.0 / static_cast< double >( average_count ) );
		stats.m_low_fps  = rate( low_sum / static_cast< double >( longest.m_kept ) );
		stats.m_min_fps  = rate( slowest );
		stats.m_max_fps  = rate( fastest );
		return stats;
	}

	latency_stats_t latency_stats( const latency_ring_t& readings, double now ) noexcept {
		latency_stats_t stats{ };
		if( readings.count( ) == 0 || now - readings.newest( 0 ).m_at >= latency_stale_seconds )
			return stats;

		// newest first: the average's readings, then the stats window's.
		const double newest = readings.newest( 0 ).m_at;
		double       sum{ };
		std::size_t  averaged{ }, count{ };
		while( count < readings.count( ) && newest - readings.newest( count ).m_at <= stats_seconds ) {
			if( newest - readings.newest( count ).m_at <= average_seconds ) {
				sum += readings.newest( count ).m_ms;
				++averaged;
			}
			++count;
		}

		// the 99th percentile, nearest rank as p2sr_trace's: the smallest of
		// the largest 1% (one at least).
		const std::size_t rank       = ( 99 * count + 99 ) / 100;
		const std::size_t high_count = count + 1 - rank;
		largest_t         largest;
		for( std::size_t age = 0; age < count; ++age )
			largest.add( readings.newest( age ).m_ms, std::min< std::size_t >( high_count, max_low_frames ) );

		stats.m_known      = true;
		stats.m_average_ms = static_cast< float >( sum / static_cast< double >( averaged ) );
		stats.m_high_ms    = largest.m_values[ 0 ];
		return stats;
	}

	std::size_t GraphColumns::add( float seconds ) noexcept {
		m_sum += seconds;
		++m_count;
		m_slowest = std::max( m_slowest, seconds );
		m_elapsed += seconds;

		// a frame longer than a column fills every column it covers, the
		// whole graph at most.
		std::size_t added{ };
		while( m_elapsed >= column_seconds && added < max_graph_columns ) {
			const graph_column_t column =
			    m_count ? graph_column_t{ m_slowest, static_cast< float >( m_sum / static_cast< double >( m_count ) ) }
			            : graph_column_t{ seconds, seconds };
			m_columns.push( column );
			m_elapsed -= column_seconds;
			m_sum     = 0.0;
			m_count   = 0;
			m_slowest = 0.0f;
			++added;
		}
		if( m_elapsed >= column_seconds )
			m_elapsed = 0.0;

		return added;
	}

	void GraphColumns::clear( ) noexcept {
		m_columns.clear( );
		m_elapsed = 0.0;
		m_sum     = 0.0;
		m_count   = 0;
		m_slowest = 0.0f;
	}

	void graph_points( const column_ring_t& columns, std::size_t shown, graph_kind_t kind, float top, char* out,
	                   std::size_t size ) noexcept {
		if( !out || size == 0 )
			return;

		shown = std::min( { shown, size - 1, max_graph_columns } );
		for( std::size_t index = 0; index < shown; ++index ) {
			const std::size_t     age    = shown - 1 - index;
			const graph_column_t* column = age < columns.count( ) ? &columns.newest( age ) : nullptr;
			if( !column || column->m_slowest < 0.0f || !( top > 0.0f ) ) {
				out[ index ] = graph_no_point;
				continue;
			}

			const float value = kind == graph_kind_t::frame_time ? column->m_slowest * 1000.0f
			                                                     : rate( column->m_average );
			out[ index ]      = graph_point( value / top );
		}
		out[ shown ] = '\0';
	}

	void Performance::clear( ) noexcept {
		m_frames.clear( );
		m_columns.clear( );
		m_delays.clear( );
		m_renders.clear( );
		m_delay_columns.clear( );
		m_delay_peak    = -1.0f;
		m_delay_last    = -1.0f;
		m_since_refresh = 0.0;
		m_narrow_at     = 0.0;
	}

	void Performance::add_latency( const latency_reading_t& reading ) noexcept {
		if( !( reading.m_ms >= 0.0f ) || !std::isfinite( reading.m_ms ) )
			return;

		if( reading.m_kind == latency_kind_t::render ) {
			m_renders.push( { reading.m_ms, m_clock } );
			return;
		}

		// the display's time where the layer gives one, the present's
		// otherwise; a switch starts the input delay afresh.
		const bool to_screen = reading.m_kind == latency_kind_t::to_screen;
		if( to_screen )
			m_screen_at = m_clock;
		else if( m_row.m_to_screen && m_clock - m_screen_at < latency_stale_seconds )
			return;
		if( to_screen != m_row.m_to_screen ) {
			m_row.m_to_screen = to_screen;
			m_delays.clear( );
			m_row.m_numbers[ static_cast< std::size_t >( perf_value_t::delay ) ].m_steps      = stale_reading;
			m_row.m_numbers[ static_cast< std::size_t >( perf_value_t::delay_high ) ].m_steps = stale_reading;
		}
		m_delays.push( { reading.m_ms, m_clock } );
		m_delay_peak = std::max< float >( m_delay_peak, reading.m_ms / 1000.0f );
	}

	std::uint32_t Performance::frame( float seconds, const perf_view_t& view, bool all ) noexcept {
		if( !( seconds > 0.0f ) || !std::isfinite( seconds ) )
			return 0;

		m_frames.push( seconds );
		m_clock += seconds;
		const std::size_t added = m_columns.add( seconds );
		// the input delay graph's columns follow the frame time graph's: the
		// longest delay since the last, or the last one's while none came.
		if( added && m_delay_peak >= 0.0f )
			m_delay_last = m_delay_peak;
		m_delay_peak = -1.0f;
		for( std::size_t column = 0; column < added; ++column )
			m_delay_columns.push( { m_delay_last, m_delay_last } );
		std::uint32_t changed = added ? graphs( view, all ) : 0;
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
		constexpr perf_value_t fitted[]{ perf_value_t::fps,   perf_value_t::frame_time, perf_value_t::low,
		                                 perf_value_t::min,   perf_value_t::delay,      perf_value_t::delay_high,
		                                 perf_value_t::render };
		const std::size_t      pair =
		    text_length( m_row.m_numbers[ static_cast< std::size_t >( perf_value_t::min ) ].m_text ) + 3 +
		    text_length( m_row.m_numbers[ static_cast< std::size_t >( perf_value_t::max ) ].m_text );
		m_narrow_at = 0.0;
		for( const perf_value_t value : fitted ) {
			readout_axis_t& number = m_row.m_numbers[ static_cast< std::size_t >( value ) ];

			const auto extremes = perf_bit( perf_value_t::min ) | perf_bit( perf_value_t::max );
			const bool text     = value == perf_value_t::min ? ( changed & extremes ) != 0
			                                                 : ( changed & perf_bit( value ) ) != 0;
			const bool moved    = text ? fit_length( number.m_fit,
                                                  value == perf_value_t::min ? pair : text_length( number.m_text ),
			                                         m_clock, at_once )
			                           : settle_fit( number.m_fit, m_clock );
			if( moved )
				m_widths |= perf_bit( value );
			m_narrow_at = next_narrowing( m_narrow_at, number.m_fit );
		}
	}

	std::uint32_t Performance::numbers( const perf_view_t& view, bool all, bool at_once ) noexcept {
		const bool shown[ number_count ]{ view.m_fps,     view.m_frame_time, view.m_low,        view.m_min_max,
		                                  view.m_min_max, view.m_delay != 0, view.m_delay == 2, view.m_render };
		bool       any = all;
		for( const bool part : shown )
			any = any || part;
		if( !any )
			return 0;

		const frame_stats_t   stats      = frame_stats( m_frames );
		const latency_stats_t delay      = latency_stats( m_delays, m_clock );
		const latency_stats_t render     = latency_stats( m_renders, m_clock );
		const auto            shown_rate = []( float fps ) { return std::min< float >( fps, max_shown_fps ); };
		const float           values[ number_count ]{ shown_rate( stats.m_fps ),
		                                              stats.m_frame_ms,
		                                              shown_rate( stats.m_low_fps ),
		                                              shown_rate( stats.m_min_fps ),
		                                              shown_rate( stats.m_max_fps ),
		                                              delay.m_average_ms,
		                                              delay.m_high_ms,
		                                              render.m_average_ms };
		const bool            known[ number_count ]{ stats.m_known, stats.m_known, stats.m_known, stats.m_known,
		                                             stats.m_known, delay.m_known, delay.m_known, render.m_known };
		std::uint32_t         changed{ };
		for( std::size_t number = 0; number < number_count; ++number ) {
			if( ( all || shown[ number ] ) && read_axis( m_row.m_numbers[ number ], values[ number ], known[ number ],
			                                             number_decimals[ number ], false ) ) {
				++m_formats;
				changed |= 1u << number;
			}
		}
		// the render time shows only where it has a source.
		if( render.m_known != m_row.m_render_known ) {
			m_row.m_render_known = render.m_known;
			changed |= perf_bit( perf_value_t::render );
		}
		if( changed || at_once )
			fit( at_once ? ( perf_bit( perf_value_t::count ) - 1 ) & ~perf_bit( perf_value_t::max ) : changed,
			     at_once );

		return changed;
	}

	std::uint32_t Performance::graphs( const perf_view_t& view, bool all ) noexcept {
		const std::size_t shown =
		    static_cast< std::size_t >( std::clamp( view.m_graph_seconds, min_graph_seconds, max_graph_seconds ) ) *
		    graph_columns_per_second;
		std::uint32_t changed{ };
		const auto    write = [ & ]( const column_ring_t& columns, bool show, graph_kind_t kind, float top,
                                  perf_value_t value ) {
            if( !all && !show )
                return;
            char  points[ max_graph_columns + 1 ];
            char* graph = this->graph( value );
            graph_points( columns, shown, kind, top, points, sizeof( points ) );
            if( std::strcmp( points, graph ) == 0 )
                return;
            std::memcpy( graph, points, sizeof( points ) );
            changed |= perf_bit( value );
		};
		write( m_columns.columns( ), view.m_frame_graph, graph_kind_t::frame_time,
		       static_cast< float >( view.m_graph_ms ), perf_value_t::frame_graph );
		write( m_columns.columns( ), view.m_fps_graph, graph_kind_t::fps, static_cast< float >( view.m_graph_fps ),
		       perf_value_t::fps_graph );
		write( m_delay_columns, view.m_delay_graph, graph_kind_t::frame_time,
		       static_cast< float >( view.m_graph_delay ), perf_value_t::delay_graph );
		return changed;
	}

	const char* Performance::text( perf_value_t value ) const noexcept {
		const auto index = static_cast< std::size_t >( value );
		if( index < number_count )
			return m_row.m_numbers[ index ].m_text;
		return index < number_count + perf_graph_count ? m_graphs[ index - number_count ] : "";
	}

	char* Performance::graph( perf_value_t value ) noexcept {
		const auto index = static_cast< std::size_t >( value );
		return index >= number_count && index < number_count + perf_graph_count ? m_graphs[ index - number_count ]
		                                                                        : nullptr;
	}
}

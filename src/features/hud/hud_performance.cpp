#include "hud_performance.h"

#include "client.h"
#include "client/game_part.h"
#include "elements/graph_element.h"
#include "vulkan_layer.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <functional>

namespace p2sr::hud {
	namespace {
		// an option that starts a group under its own heading in the editor,
		// for an element with a long list.
		constexpr option_t grouped( const char* group, option_t option ) noexcept {
			option.m_group = group;
			return option;
		}

		// the input delay: off, its average, or with its 1% high.
		constexpr setting_choice_t input_delay_choices[]{
		    { "off", "Off" }, { "average", "Average" }, { "with_high", "With 1% high" } };

		constexpr option_t input_delay{
		    "input_delay", "Input delay", option_type_t::choice, 0, 0, 0, 0, input_delay_choices, 3, nullptr, "Latency" };

		constexpr option_t graph_length{
		    "graph_length", "Graph length", option_type_t::number, 5, min_graph_seconds, max_graph_seconds, 1,
		    nullptr, 0, "s", nullptr };
		constexpr option_t graph_ms{
		    "graph_ms", "Frame time graph top", option_type_t::number, 20, 5, 100, 5, nullptr, 0, "ms", nullptr };
		constexpr option_t graph_fps{
		    "graph_fps", "FPS graph top", option_type_t::number, 300, 30, 1000, 10, nullptr, 0, "FPS", nullptr };
		constexpr option_t graph_delay{
		    "graph_delay", "Input delay graph top", option_type_t::number, 40, 10, 200, 5, nullptr, 0, "ms", nullptr };

		// a latency has the room of its usual reading, "29.0", before the first one came.
		constexpr std::size_t latency_length{ 4 };

		// readings taken at once at most.
		constexpr std::size_t max_latency_readings{ 96 };

		// the slowest 1% of max_frames, rounded up.
		constexpr std::size_t max_low_frames{ ( max_frames + 99 ) / 100 };

		constexpr double column_seconds{ 1.0 / static_cast< double >( graph_columns_per_second ) };

		float rate( double seconds ) noexcept {
			return seconds > 0.0 ? static_cast< float >( 1.0 / seconds ) : 0.0f;
		}

		// the largest share of max_frames values: a min-heap of them, its top the
		// smallest, replaced by any value larger than it.
		struct largest_t {
			std::array< float, max_low_frames > m_values{ };
			std::size_t                         m_kept{ };

			void add( float value, std::size_t keep ) noexcept {
				if( m_kept < keep ) {
					m_values[ m_kept++ ] = value;
					std::push_heap( m_values.begin( ), m_values.begin( ) + m_kept, std::greater< float >( ) );
				}
				else if( value > m_values[ 0 ] ) {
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

		// the numbers from those sums.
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
		// the frame belongs to the column being filled.
		m_sum += seconds;
		++m_count;
		m_slowest = std::max( m_slowest, seconds );
		m_elapsed += seconds;

		// a frame longer than a column fills every column it covers, the
		// whole graph at most.
		std::size_t added{ };
		while( m_elapsed >= column_seconds && added < max_graph_columns ) {
			graph_column_t column{ seconds, seconds };
			if( m_count )
				column = { m_slowest, static_cast< float >( m_sum / static_cast< double >( m_count ) ) };

			m_columns.push( column );
			m_elapsed -= column_seconds;
			m_sum     = 0.0;
			m_count   = 0;
			m_slowest = 0.0f;
			++added;
		}

		// longer than the whole graph: what is left of it doesn't count.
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

		// oldest first; a column that isn't there yet has no point.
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
			number( perf_value_t::delay ).m_steps      = stale_reading;
			number( perf_value_t::delay_high ).m_steps = stale_reading;
		}

		m_delays.push( { reading.m_ms, m_clock } );
		m_delay_peak = std::max< float >( m_delay_peak, reading.m_ms / 1000.0f );
	}

	void Performance::frame( float seconds, const perf_view_t& view ) noexcept {
		if( !( seconds > 0.0f ) || !std::isfinite( seconds ) )
			return;

		// the frame, and the graph columns it completed.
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

		// new columns redraw the graphs, the numbers wait for their next refresh.
		if( added )
			graphs( view );

		m_since_refresh += seconds;

		if( m_since_refresh >= perf_refresh_seconds ) {
			m_since_refresh = 0.0;
			numbers( view );
		}
	}

	void Performance::refresh( const perf_view_t& view ) noexcept {
		numbers( view );
		graphs( view );
	}

	void Performance::numbers( const perf_view_t& view ) noexcept {
		if( !view.numbers( ) )
			return;

		// what the frames and latencies come to.
		const frame_stats_t   stats  = frame_stats( m_frames );
		const latency_stats_t delay  = latency_stats( m_delays, m_clock );
		const latency_stats_t render = latency_stats( m_renders, m_clock );

		struct number_t {
			bool        m_shown;
			float       m_value;
			bool        m_known;
			std::size_t m_decimals;
		};

		// in perf_value_t's order.
		const number_t numbers[ perf_number_count ]{
		    { view.m_fps != 0, stats.m_fps, stats.m_known, 0 },
		    { view.m_frame_time != 0, stats.m_frame_ms, stats.m_known, 2 },
		    { view.m_low != 0, stats.m_low_fps, stats.m_known, 0 },
		    { view.m_min_max != 0, stats.m_min_fps, stats.m_known, 0 },
		    { view.m_min_max != 0, stats.m_max_fps, stats.m_known, 0 },
		    { view.m_delay != 0, delay.m_average_ms, delay.m_known, 1 },
		    { view.m_delay == 2, delay.m_high_ms, delay.m_known, 1 },
		    { view.m_render != 0, render.m_average_ms, render.m_known, 1 },
		};

		// format the shown ones that read differently.
		const std::uint64_t formats = m_formats;

		for( std::size_t index = 0; index < perf_number_count; ++index ) {
			const number_t& now = numbers[ index ];

			if( now.m_shown && read_axis( m_row.m_numbers[ index ], now.m_value, now.m_known, now.m_decimals ) )
				++m_formats;
		}

		// the slowest and the fastest read as one: "28 / 75".
		if( view.m_min_max && m_formats != formats )
			std::snprintf( m_row.m_min_max, sizeof( m_row.m_min_max ), "%s / %s", text( perf_value_t::min ),
			               text( perf_value_t::max ) );

		// the render time shows only where it has a source.
		m_row.m_render_known = render.m_known;
	}

	void Performance::graphs( const perf_view_t& view ) noexcept {
		const std::int32_t seconds = std::clamp( view.m_graph_seconds, min_graph_seconds, max_graph_seconds );
		const std::size_t  shown   = static_cast< std::size_t >( seconds ) * graph_columns_per_second;

		const auto write = [ & ]( perf_value_t value, const column_ring_t& columns, graph_kind_t kind,
		                          std::int32_t top ) {
			graph_points( columns, shown, kind, static_cast< float >( top ), graph( value ), max_graph_columns + 1 );
		};

		if( view.m_frame_graph )
			write( perf_value_t::frame_graph, m_columns.columns( ), graph_kind_t::frame_time, view.m_graph_ms );

		if( view.m_fps_graph )
			write( perf_value_t::fps_graph, m_columns.columns( ), graph_kind_t::fps, view.m_graph_fps );

		if( view.m_delay_graph )
			write( perf_value_t::delay_graph, m_delay_columns, graph_kind_t::frame_time, view.m_graph_delay );
	}

	const char* Performance::text( perf_value_t value ) const noexcept {
		const auto index = static_cast< std::size_t >( value );
		if( index < perf_number_count )
			return m_row.m_numbers[ index ].m_text;

		return m_graphs[ index - perf_number_count ];
	}

	// -- the element --

	// the frame rate alone by default. the editor lists the options in four groups.
	PerformanceElement::PerformanceElement( ) : HudElement{ "performance", "Performance" } {
		// at the top edge's middle, clear of the corners.
		place( anchor_t::top, 0.0f, margin_y );
		off_by_default( );

		option( grouped( "Frame rate", on( "fps", "FPS" ) ), m_view.m_fps );
		option( off( "frame_time", "Frame time" ), m_view.m_frame_time );
		option( off( "low", "1% low" ), m_view.m_low );
		option( off( "min_max", "Min / max" ), m_view.m_min_max );

		option( input_delay, m_view.m_delay );
		option( off( "render_time", "Render time (Reflex)" ), m_view.m_render );

		option( grouped( "Graphs", off( "frame_graph", "Frame time graph" ) ), m_view.m_frame_graph );
		option( off( "fps_graph", "FPS graph" ), m_view.m_fps_graph );
		option( off( "delay_graph", "Input delay graph" ), m_view.m_delay_graph );
		option( graph_length, m_view.m_graph_seconds );
		option( graph_ms, m_view.m_graph_ms );
		option( graph_fps, m_view.m_graph_fps );
		option( graph_delay, m_view.m_graph_delay );

		option( in_look( off( "title", "Title" ) ) );
		option( in_look( on( "labels", "Labels" ) ) );
		option( layout_option );

		// the numbers.
		perf_row_t& row  = m_performance.row( );
		const auto  text = [ & ]( perf_value_t value ) -> auto& {
            return row.m_numbers[ static_cast< std::size_t >( value ) ].m_text;
		};

		number( "fps", text( perf_value_t::fps ) );
		number( "frame_time", text( perf_value_t::frame_time ) );
		number( "low", text( perf_value_t::low ) );
		number( "min_max", row.m_min_max );
		number( "delay", text( perf_value_t::delay ), latency_length );
		number( "delay_high", text( perf_value_t::delay_high ), latency_length );
		number( "render", text( perf_value_t::render ), latency_length );

		// where the latencies come from.
		value( "to_screen", row.m_to_screen );
		value( "render_known", row.m_render_known );

		// the graphs.
		value( "frame_graph", m_performance.graph( perf_value_t::frame_graph ) );
		value( "fps_graph", m_performance.graph( perf_value_t::fps_graph ) );
		value( "delay_graph", m_performance.graph( perf_value_t::delay_graph ) );
	}

	void PerformanceElement::comes_on( ) {
		m_performance.clear( );
	}

	void PerformanceElement::goes_off( ) {
		measure_latency( false, false );
	}

	void PerformanceElement::update( const hud_frame_t& frame ) {
		// a part turned on, or a graph's length or top changed, shows at once.
		if( fresh( ) )
			m_performance.refresh( m_view );

		measure_latency( m_view.delay( ), m_view.m_render != 0 );
		m_performance.frame( frame.m_seconds, m_view );
	}

	void PerformanceElement::measure_latency( bool delay, bool render ) {
		// nothing at all while no latency shows: the source is told
		// once that it stops, and times nothing after.
		const bool measures = delay || render;
		if( !measures && !m_measuring )
			return;

		m_measuring = measures;

		// hand over what came since the last frame.
		latency_reading_t readings[ max_latency_readings ];
		const std::size_t count = take_latencies( delay, render, readings, max_latency_readings );

		for( std::size_t index = 0; index < count; ++index )
			m_performance.add_latency( readings[ index ] );
	}

	// the frame trace's input delay, then the Vulkan layer's render time.
	std::size_t PerformanceElement::take_latencies( bool delay, bool render, latency_reading_t* out, std::size_t max ) {
		FrameMetrics* const metrics = client( ).game( ).m_frame_metrics.get( );

		if( metrics )
			metrics->set_live( delay );

		vulkan_layer( ).set_live_timings( render );

		// take the readings since the last call.
		std::size_t count{ };

		if( metrics && delay )
			count += metrics->take_latencies( out, max );

		if( render )
			count += vulkan_layer( ).take_render_times( out + count, max - count );

		return count;
	}
}

#include "hud_performance.h"

#include "elements/graph_element.h"
#include "hud_elements.h"

#include <algorithm>
#include <cmath>
#include <cstring>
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

		constexpr option_t performance_table[]{
		    grouped( "Frame rate", on( "fps", "FPS" ) ),
		    off( "frame_time", "Frame time" ),
		    off( "low", "1% low" ),
		    off( "min_max", "Min / max" ),
		    { "input_delay", "Input delay", option_type_t::choice, 0, 0, 0, 0, input_delay_choices, 3, nullptr,
		      "Latency" },
		    off( "render_time", "Render time (Reflex)" ),
		    grouped( "Graphs", off( "frame_graph", "Frame time graph" ) ),
		    off( "fps_graph", "FPS graph" ),
		    off( "delay_graph", "Input delay graph" ),
		    { "graph_length", "Graph length", option_type_t::number, 5, min_graph_seconds, max_graph_seconds, 1,
		      nullptr, 0, "s", nullptr },
		    { "graph_ms", "Frame time graph top", option_type_t::number, 20, 5, 100, 5, nullptr, 0, "ms", nullptr },
		    { "graph_fps", "FPS graph top", option_type_t::number, 300, 30, 1000, 10, nullptr, 0, "FPS", nullptr },
		    { "graph_delay", "Input delay graph top", option_type_t::number, 40, 10, 200, 5, nullptr, 0, "ms",
		      nullptr },
		    in_look( off( "title", "Title" ) ),
		    in_look( on( "labels", "Labels" ) ),
		    readout_layout,
		};

		// the performance overlay's graphs in the "hud" model, in perf_value_t's
		// order; its numbers are one row, "perf" (perf_row_t).
		// "29.0"
		constexpr std::size_t latency_length{ 4 };

		constexpr const char* performance_graph_names[]{ "perf_frame_graph", "perf_fps_graph", "perf_delay_graph" };
		static_assert( sizeof( performance_graph_names ) / sizeof( performance_graph_names[ 0 ] ) == perf_graph_count,
		               "one name per graph" );

		// the overlay's options as Performance reads them.
		perf_view_t performance_view( const option_values_t& values ) noexcept {
			const auto option = [ & ]( std::size_t index ) { return values[ common_option_count + index ]; };

			// in performance_table's order.
			perf_view_t view{ };
			view.m_fps           = option( 0 ) != 0;
			view.m_frame_time    = option( 1 ) != 0;
			view.m_low           = option( 2 ) != 0;
			view.m_min_max       = option( 3 ) != 0;
			view.m_delay         = option( 4 );
			view.m_render        = option( 5 ) != 0;
			view.m_frame_graph   = option( 6 ) != 0;
			view.m_fps_graph     = option( 7 ) != 0;
			view.m_delay_graph   = option( 8 ) != 0;
			view.m_graph_seconds = option( 9 );
			view.m_graph_ms      = option( 10 );
			view.m_graph_fps     = option( 11 );
			view.m_graph_delay   = option( 12 );

			return view;
		}

		// the overlay's row: its numbers' texts in perf_value_t's
		// order, then their widths (min's for the min / max pair).
		// clang-format off
		constexpr const char* performance_ids[ perf_number_count ]{ "fps", "frame_time", "low",        "min",
		                                                            "max", "delay",      "delay_high", "render" };
		constexpr const char* performance_width_ids[ perf_number_count ]{
		    "fps_width", "frame_time_width", "low_width",        "min_max_width",
		    nullptr,     "delay_width",      "delay_high_width", "render_width" };
		// clang-format on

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
			number( perf_value_t::delay ).m_steps      = stale_reading;
			number( perf_value_t::delay_high ).m_steps = stale_reading;
		}

		m_delays.push( { reading.m_ms, m_clock } );
		m_delay_peak = std::max< float >( m_delay_peak, reading.m_ms / 1000.0f );
	}

	std::uint32_t Performance::frame( float seconds, const perf_view_t& view, bool all ) noexcept {
		if( !( seconds > 0.0f ) || !std::isfinite( seconds ) )
			return 0;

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
		constexpr perf_value_t fitted[]{ perf_value_t::fps, perf_value_t::frame_time, perf_value_t::low,
		                                 perf_value_t::min, perf_value_t::delay, perf_value_t::delay_high,
		                                 perf_value_t::render };

		// the min / max pair fits as one text, "28 / 75", in min's fit.
		constexpr std::uint32_t pair_bits   = perf_bit( perf_value_t::min ) | perf_bit( perf_value_t::max );
		const std::size_t       pair_length = text_length( number( perf_value_t::min ).m_text ) + 3 +
		                                text_length( number( perf_value_t::max ).m_text );
		m_narrow_at = 0.0;

		for( const perf_value_t value : fitted ) {
			readout_axis_t& shown  = number( value );
			const bool      pair   = value == perf_value_t::min;
			std::size_t     length = pair ? pair_length : text_length( shown.m_text );
			bool            moved  = false;

			// a latency has the room of its usual reading before the first one came.
			if( value >= perf_value_t::delay )
				length = std::max( length, latency_length );

			// a new text fits at once; an old one may be due to narrow.
			if( changed & ( pair ? pair_bits : perf_bit( value ) ) )
				moved = fit_length( shown.m_fit, length, m_clock, at_once );
			else
				moved = settle_fit( shown.m_fit, m_clock );

			if( moved )
				m_widths |= perf_bit( value );

			m_narrow_at = next_narrowing( m_narrow_at, shown.m_fit );
		}
	}

	std::uint32_t Performance::numbers( const perf_view_t& view, bool all, bool at_once ) noexcept {
		if( !all && !view.numbers( ) )
			return 0;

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
		    { view.m_fps, stats.m_fps, stats.m_known, 0 },
		    { view.m_frame_time, stats.m_frame_ms, stats.m_known, 2 },
		    { view.m_low, stats.m_low_fps, stats.m_known, 0 },
		    { view.m_min_max, stats.m_min_fps, stats.m_known, 0 },
		    { view.m_min_max, stats.m_max_fps, stats.m_known, 0 },
		    { view.m_delay != 0, delay.m_average_ms, delay.m_known, 1 },
		    { view.m_delay == 2, delay.m_high_ms, delay.m_known, 1 },
		    { view.m_render, render.m_average_ms, render.m_known, 1 },
		};

		// format the shown ones that read differently.
		std::uint32_t changed{ };

		for( std::size_t index = 0; index < perf_number_count; ++index ) {
			const number_t& now = numbers[ index ];
			if( !all && !now.m_shown )
				continue;

			if( read_axis( m_row.m_numbers[ index ], now.m_value, now.m_known, now.m_decimals, false ) ) {
				++m_formats;
				changed |= 1u << index;
			}
		}

		// the render time shows only where it has a source.
		if( render.m_known != m_row.m_render_known ) {
			m_row.m_render_known = render.m_known;
			changed |= perf_bit( perf_value_t::render );
		}

		// their widths follow; every one at once when an option changed.
		constexpr std::uint32_t every_width = ( perf_bit( perf_value_t::count ) - 1 ) & ~perf_bit( perf_value_t::max );
		if( changed || at_once )
			fit( at_once ? every_width : changed, at_once );

		return changed;
	}

	std::uint32_t Performance::graphs( const perf_view_t& view, bool all ) noexcept {
		const std::int32_t seconds = std::clamp( view.m_graph_seconds, min_graph_seconds, max_graph_seconds );
		const std::size_t  shown   = static_cast< std::size_t >( seconds ) * graph_columns_per_second;
		std::uint32_t      changed{ };

		if( all || view.m_frame_graph )
			changed |= write_graph( perf_value_t::frame_graph, m_columns.columns( ), shown, graph_kind_t::frame_time,
			                        static_cast< float >( view.m_graph_ms ) );

		if( all || view.m_fps_graph )
			changed |= write_graph( perf_value_t::fps_graph, m_columns.columns( ), shown, graph_kind_t::fps,
			                        static_cast< float >( view.m_graph_fps ) );

		if( all || view.m_delay_graph )
			changed |= write_graph( perf_value_t::delay_graph, m_delay_columns, shown, graph_kind_t::frame_time,
			                        static_cast< float >( view.m_graph_delay ) );

		return changed;
	}

	// a graph's points again; its bit when they changed.
	std::uint32_t Performance::write_graph( perf_value_t value, const column_ring_t& columns, std::size_t shown,
	                                        graph_kind_t kind, float top ) noexcept {
		char points[ max_graph_columns + 1 ];
		graph_points( columns, shown, kind, top, points, sizeof( points ) );

		char* bound = graph( value );
		if( std::strcmp( points, bound ) == 0 )
			return 0;

		std::memcpy( bound, points, sizeof( points ) );
		return perf_bit( value );
	}

	const char* Performance::text( perf_value_t value ) const noexcept {
		const auto index = static_cast< std::size_t >( value );
		if( index < perf_number_count )
			return m_row.m_numbers[ index ].m_text;

		return index < perf_number_count + perf_graph_count ? m_graphs[ index - perf_number_count ] : "";
	}

	char* Performance::graph( perf_value_t value ) noexcept {
		const auto index = static_cast< std::size_t >( value );
		if( index < perf_number_count || index >= perf_number_count + perf_graph_count )
			return nullptr;

		return m_graphs[ index - perf_number_count ];
	}

	// the frame rate alone by default. the editor lists the options in four groups.
	const option_table_t performance_options{ performance_table, std::size( performance_table ) };

	void Hud::bind_performance( model_binder_t& bind ) {
		m_performance.clear( );
		m_performance_live = false;

		// the graphs are values.
		for( std::size_t graph = 0; graph < perf_graph_count; ++graph )
			bind.also( m_sources.m_ui->bind_text(
			    m_model, performance_graph_names[ graph ],
			    m_performance.graph( static_cast< perf_value_t >( perf_number_count + graph ) ),
			    max_graph_columns + 1 ) );

		// the numbers and their widths, one row.
		std::array< ui_field_t, 2 * perf_number_count + 2 > fields{ };
		std::size_t                                         field_count{ };

		for( std::size_t value = 0; value < perf_number_count; ++value ) {
			const std::size_t number = offsetof( perf_row_t, m_numbers ) + value * sizeof( readout_axis_t );
			fields[ field_count++ ]  = number_text( performance_ids[ value ], number );

			if( performance_width_ids[ value ] )
				fields[ field_count++ ] = number_width( performance_width_ids[ value ], number );
		}

		// where the latencies come from.
		fields[ field_count++ ] = { "to_screen", ui_value_t::toggle, offsetof( perf_row_t, m_to_screen ), 0 };
		fields[ field_count++ ] = { "render_known", ui_value_t::toggle, offsetof( perf_row_t, m_render_known ), 0 };
		bind.also( m_sources.m_ui->bind_list( m_model, "perf", fields.data( ), field_count, &m_performance.row( ),
		                                      sizeof( perf_row_t ), &m_view_rows ) );
	}

	// a part turned on, or a graph's length or top changed, shows at once;
	// the editor's preview shows every part.
	void Hud::refresh_performance( ) {
		const perf_view_t view = performance_view( m_views[ performance_element ] );
		push_performance( m_performance.refresh( view, m_preview ) );
	}

	void Hud::push_performance( std::uint32_t changed ) {
		// the graphs, each a value of its own.
		for( std::size_t graph = 0; changed && graph < perf_graph_count; ++graph ) {
			if( changed & perf_bit( static_cast< perf_value_t >( perf_number_count + graph ) ) )
				push( performance_graph_names[ graph ] );
		}

		// the numbers are one row: any of them, or a width, pushes it.
		if( m_performance.take_widths( ) || ( changed & ( perf_bit( perf_value_t::frame_graph ) - 1 ) ) )
			push( "perf" );
	}

	void Hud::update_performance( float frame_time ) {
		const perf_view_t view = performance_view( m_views[ performance_element ] );

		// it starts afresh each time it comes on.
		if( !m_performance_live ) {
			m_performance.clear( );
			m_performance_live = true;
			push_performance( m_performance.refresh( view, m_preview ) );
		}

		measure_latency( view.m_delay != 0 || view.m_delay_graph, view.m_render );
		push_performance( m_performance.frame( frame_time, view, m_preview ) );
	}

	void Hud::stop_performance( ) {
		m_performance_live = false;
		measure_latency( false, false );
	}

	void Hud::measure_latency( bool delay, bool render ) {
		// nothing at all while no latency shows: the source is told
		// once that it stops, and times nothing after.
		const bool on = delay || render;
		if( !m_sources.m_latency || ( !on && !m_latency_on ) )
			return;

		m_latency_on = on;

		// hand over what came since the last frame.
		latency_reading_t readings[ max_latency_readings ];

		const std::size_t count = m_sources.m_latency( m_sources.m_latency_context, delay, render, readings,
		                                               max_latency_readings );
		for( std::size_t index = 0; index < count; ++index )
			m_performance.add_latency( readings[ index ] );
	}
}

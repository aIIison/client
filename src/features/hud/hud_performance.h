#pragma once

#include "frame_latency.h"
#include "hud_element.h"

#include <array>
#include <cstddef>
#include <cstdint>

// the HUD's performance overlay: the frame rate and time, the input delay and render time, and graphs of them. frames
// go into fixed rings, so a frame allocates nothing; the numbers are worked out perf_refresh_seconds apart, and only
// those that changed are formatted. all but the element itself is plain logic, so the tests cover it without a game.
namespace p2sr::hud {
	// frames looked back over at most: the stats window at up to about 800 FPS.
	inline constexpr std::size_t max_frames{ 4096 };

	// how often the numbers are worked out and formatted again.
	inline constexpr double perf_refresh_seconds{ 0.25 };

	// the frame rate and frame time average this much of the newest frames,
	// so they read steadily; the 1% low and the slowest and fastest frames
	// look at this much.
	inline constexpr double average_seconds{ 0.5 };
	inline constexpr double stats_seconds{ 5.0 };

	// a latency reads as unknown once none came for this long: the render
	// time's readings come in batches of 16 frames.
	inline constexpr double latency_stale_seconds{ 2.0 };

	// a graph's column covers this much time: the slowest frame in it for
	// the frame time graph, the frames' average rate for the FPS graph. a
	// graph is 2 to 10 seconds long.
	inline constexpr std::size_t  graph_columns_per_second{ 30 };
	inline constexpr std::int32_t min_graph_seconds{ 2 };
	inline constexpr std::int32_t max_graph_seconds{ 10 };
	inline constexpr std::size_t  max_graph_columns{ graph_columns_per_second *
                                                    static_cast< std::size_t >( max_graph_seconds ) };

	// the last capacity values pushed, in a fixed array: pushing never
	// allocates, and the oldest drops out.
	template < typename value_t, std::size_t capacity >
	class Ring {
	public:
		void push( const value_t& value ) noexcept {
			m_values[ m_next ] = value;
			m_next             = ( m_next + 1 ) % capacity;

			if( m_count < capacity )
				++m_count;
		}

		void clear( ) noexcept {
			m_next  = 0;
			m_count = 0;
		}

		std::size_t count( ) const noexcept {
			return m_count;
		}

		// by age: 0 the newest, up to count( ) - 1.
		const value_t& newest( std::size_t age ) const noexcept {
			return m_values[ ( m_next + capacity - 1 - age % capacity ) % capacity ];
		}

	private:
		std::array< value_t, capacity > m_values{ };
		std::size_t                     m_next{ };
		std::size_t                     m_count{ };
	};

	// frame times in seconds, newest last.
	using frame_ring_t = Ring< float, max_frames >;

	// frames' latencies in milliseconds, each with when it came (the
	// overlay's clock), newest last.
	struct latency_sample_t {
		float  m_ms;
		double m_at;
	};

	using latency_ring_t = Ring< latency_sample_t, max_frames >;

	// a latency's numbers: the average of the readings in the average_seconds before the newest, and the 1% high, the
	// 99th percentile of those in the stats_seconds before it; unknown once the newest is latency_stale_seconds old at
	// now.
	struct latency_stats_t {
		bool  m_known{ };
		float m_average_ms{ };
		float m_high_ms{ };
	};

	latency_stats_t latency_stats( const latency_ring_t& readings, double now ) noexcept;

	// the numbers the overlay shows, in frames per second and milliseconds.
	struct frame_stats_t {
		bool  m_known{ };     // false without a frame: every number shows as missing
		float m_fps{ };       // frames over their time, the newest average_window
		float m_frame_ms{ };  // the same frames' average time
		float m_low_fps{ };   // the rate of the slowest 1% of frames (one at least), the newest stats_window
		float m_min_fps{ };   // the slowest frame's rate in the same frames
		float m_max_fps{ };   // the fastest frame's rate
	};

	// the stats of the newest frames: the average over the frames that make
	// up average_window seconds, the rest over stats_window seconds (each
	// window takes the frame that crosses it, so one frame at least).
	frame_stats_t frame_stats( const frame_ring_t& frames, double average_window = average_seconds,
	                           double stats_window = stats_seconds ) noexcept;

	// one column of the graphs: the slowest frame that ended in it, and the
	// average time of those frames; both in seconds.
	struct graph_column_t {
		float m_slowest;
		float m_average;
	};

	using column_ring_t = Ring< graph_column_t, max_graph_columns >;

	// frames into graph columns of 1 / graph_columns_per_second seconds each.
	// a frame longer than a column fills each column it covers. add says how
	// many columns were completed.
	class GraphColumns {
	public:
		std::size_t add( float seconds ) noexcept;
		void        clear( ) noexcept;

		const column_ring_t& columns( ) const noexcept {
			return m_columns;
		}

	private:
		column_ring_t m_columns;
		double        m_elapsed{ };  // since the last column was completed
		double        m_sum{ };
		std::size_t   m_count{ };
		float         m_slowest{ };
	};

	// what a graph plots: the frame time (each column's slowest frame, in
	// milliseconds) or the frame rate (each column's average).
	enum class graph_kind_t : std::uint8_t {
		frame_time,
		fps,
	};

	// the graph's points (graph_element.h) of the newest shown columns, oldest first, each a fraction of top
	// (milliseconds or FPS); a column not there yet, or with a negative slowest frame (no input delay), is
	// graph_no_point. shown is capped to what fits in size and to max_graph_columns.
	void graph_points( const column_ring_t& columns, std::size_t shown, graph_kind_t kind, float top, char* out,
	                   std::size_t size ) noexcept;

	// which parts of the overlay show, and its graphs' length and scale: the element's options.
	struct perf_view_t {
		std::int32_t m_fps{ 1 };
		std::int32_t m_frame_time{ };
		std::int32_t m_low{ };
		std::int32_t m_min_max{ };
		std::int32_t m_frame_graph{ };
		std::int32_t m_fps_graph{ };
		std::int32_t m_graph_seconds{ 5 };
		std::int32_t m_graph_ms{ 20 };    // the frame time graph's top
		std::int32_t m_graph_fps{ 300 };  // the FPS graph's top
		std::int32_t m_delay{ };          // the input delay: 0 off, 1 its average, 2 with its 1% high
		std::int32_t m_render{ };
		std::int32_t m_delay_graph{ };
		std::int32_t m_graph_delay{ 40 };  // the input delay graph's top, in ms

		// whether any number shows, and whether the input delay does: only then is it measured.
		bool numbers( ) const noexcept {
			return m_fps || m_frame_time || m_low || m_min_max || m_delay || m_render;
		}

		bool delay( ) const noexcept {
			return m_delay || m_delay_graph;
		}
	};

	// what the overlay shows.
	enum class perf_value_t : std::uint32_t {
		fps,
		frame_time,
		low,
		min,
		max,
		delay,
		delay_high,
		render,
		frame_graph,
		fps_graph,
		delay_graph,
		count
	};

	// the numbers, fps to render, come before the graphs.
	inline constexpr std::size_t perf_number_count{ static_cast< std::size_t >( perf_value_t::render ) + 1 };
	inline constexpr std::size_t perf_graph_count{ static_cast< std::size_t >( perf_value_t::count ) -
	                                               perf_number_count };

	// what the overlay's numbers show.
	struct perf_row_t {
		std::array< readout_axis_t, perf_number_count > m_numbers{ };        // in perf_value_t's order
		char                                            m_min_max[ 52 ]{ };  // "28 / 75"

		bool m_to_screen{ };     // the input delay runs to the display, else to the present
		bool m_render_known{ };  // the render time has a source
	};

	// the overlay's state: the rings and the texts its document reads. game thread only.
	class Performance {
	public:
		// forgets every frame: the numbers read as missing until the next.
		void clear( ) noexcept;

		// one frame of seconds (ignored unless above 0): recorded, and once perf_refresh_seconds passed since the last
		// refresh the shown numbers are worked out and formatted again; a shown graph gets its points again when a
		// column was completed.
		void frame( float seconds, const perf_view_t& view ) noexcept;

		// the shown numbers and graphs now (an option changed).
		void refresh( const perf_view_t& view ) noexcept;

		// a frame's latency, from the one source behind p2sr_trace: its input delay to the display or to the present,
		// or its render time. once a display time comes the input delay runs to the display; it falls back to the
		// present when none came for latency_stale_seconds.
		void add_latency( const latency_reading_t& reading ) noexcept;

		// what the overlay shows; "" before it first showed.
		const char* text( perf_value_t value ) const noexcept;

		// what its document reads: a graph's text, and the numbers with the latencies' sources.
		using graph_text_t = char[ max_graph_columns + 1 ];

		graph_text_t& graph( perf_value_t value ) noexcept {
			return m_graphs[ static_cast< std::size_t >( value ) - perf_number_count ];
		}

		perf_row_t& row( ) noexcept {
			return m_row;
		}

		const perf_row_t& row( ) const noexcept {
			return m_row;
		}

		// numbers formatted so far, so the tests can see a still overlay formats nothing.
		std::uint64_t formats( ) const noexcept {
			return m_formats;
		}

	private:
		void numbers( const perf_view_t& view ) noexcept;
		void graphs( const perf_view_t& view ) noexcept;

		readout_axis_t& number( perf_value_t value ) noexcept {
			return m_row.m_numbers[ static_cast< std::size_t >( value ) ];
		}

		// the frames.
		frame_ring_t m_frames;
		GraphColumns m_columns;
		double       m_since_refresh{ };
		double       m_clock{ };  // the frames' seconds, for the latencies

		// the latencies.
		latency_ring_t m_delays;        // to the display while m_row.m_to_screen, else to the present
		latency_ring_t m_renders;       // render times
		double         m_screen_at{ };  // the last display time came then

		// the input delay graph: each column's longest input delay, in
		// seconds as a frame time column's slowest frame; -1 for none. the
		// longest since the last column, -1 while none came.
		column_ring_t m_delay_columns;
		float         m_delay_peak{ -1.0f };
		float         m_delay_last{ -1.0f };

		// what shows.
		perf_row_t    m_row{ };
		graph_text_t  m_graphs[ perf_graph_count ]{ };
		std::uint64_t m_formats{ };
	};

	class PerformanceElement : public HudElement< PerformanceElement > {
	public:
		PerformanceElement( );

		// as shown.
		const Performance& values( ) const noexcept {
			return m_performance;
		}

	protected:
		// the frames' latencies since the last call, max at most: those to time from now on, the input delay and the
		// render time. with neither the source times nothing any more.
		virtual std::size_t take_latencies( bool delay, bool render, latency_reading_t* out, std::size_t max );

	private:
		void comes_on( ) override;
		void goes_off( ) override;
		void update( const hud_frame_t& frame ) override;
		void measure_latency( bool delay, bool render );

		Performance m_performance;
		perf_view_t m_view{ };
		bool        m_measuring{ };  // the latencies' source was last told to time
	};
}

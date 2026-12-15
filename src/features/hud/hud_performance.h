#pragma once

#include "hud_readouts.h"

#include <array>
#include <cstddef>
#include <cstdint>

// the HUD's performance overlay (#502): the frame rate as one number, or with
// the frame time, the 1% low, the slowest and fastest frames and graphs of
// the frame time and the frame rate. The frames' times go into fixed rings,
// so a frame allocates nothing; the numbers are worked out and formatted
// only perf_refresh_seconds apart, and only those shown and reading
// differently; a graph's points are written only when a column of it is
// complete and it shows. Pure logic on plain data, so the tests cover it
// without a UI or a game.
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

	// the highest rate the numbers show, the most fps_max allows: a faster
	// one reads as this, so a rate is three digits at most (#1206).
	inline constexpr float max_shown_fps{ 999.0f };

	// a graph's column covers this much time: the slowest frame in it for
	// the frame time graph, the frames' average rate for the FPS graph. a
	// graph is 2 to 10 seconds long.
	inline constexpr std::size_t  graph_columns_per_second{ 30 };
	inline constexpr std::int32_t min_graph_seconds{ 2 };
	inline constexpr std::int32_t max_graph_seconds{ 10 };
	inline constexpr std::size_t  max_graph_columns{ graph_columns_per_second * static_cast< std::size_t >( max_graph_seconds ) };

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
	frame_stats_t frame_stats( const frame_ring_t& frames, double average_window = average_seconds, double stats_window = stats_seconds ) noexcept;

	// one column of the graphs: the slowest frame that ended in it, and the
	// average time of those frames; both in seconds.
	struct graph_column_t {
		float m_slowest;
		float m_average;
	};

	using column_ring_t = Ring< graph_column_t, max_graph_columns >;

	// frames into graph columns of 1 / graph_columns_per_second seconds each.
	// a frame longer than a column fills each column it covers. add is true
	// when a column (or more) was completed.
	class GraphColumns {
	public:
		bool add( float seconds ) noexcept;
		void clear( ) noexcept;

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

	// the graph's points (graph_element.h) of the newest shown columns,
	// oldest first, each a fraction of top (milliseconds or FPS); a column
	// not there yet is graph_no_point. shown is capped to what fits in size
	// and to max_graph_columns.
	void graph_points( const column_ring_t& columns, std::size_t shown, graph_kind_t kind, float top, char* out, std::size_t size ) noexcept;

	// which parts of the overlay show, and its graphs' length and scale: the
	// element's options.
	struct perf_view_t {
		bool         m_fps{ true };
		bool         m_frame_time{ };
		bool         m_low{ };
		bool         m_min_max{ };
		bool         m_frame_graph{ };
		bool         m_fps_graph{ };
		std::int32_t m_graph_seconds{ 5 };
		std::int32_t m_graph_ms{ 20 };    // the frame time graph's top
		std::int32_t m_graph_fps{ 300 };  // the FPS graph's top
	};

	// the overlay's values that changed, as bits of perf_changed( ).
	enum class perf_value_t : std::uint32_t {
		fps,
		frame_time,
		low,
		min,
		max,
		frame_graph,
		fps_graph,
		count
	};

	inline constexpr std::uint32_t perf_bit( perf_value_t value ) noexcept {
		return 1u << static_cast< std::uint32_t >( value );
	}

	// the numbers, fps to max, come before the graphs.
	inline constexpr std::size_t perf_number_count{ static_cast< std::size_t >( perf_value_t::max ) + 1 };

	// the overlay's state: the rings and the text bound to the HUD's model.
	// game thread only.
	class Performance {
	public:
		// forgets every frame: the numbers read as missing until the next.
		void clear( ) noexcept;

		// one frame of seconds (ignored unless above 0): recorded, and once
		// perf_refresh_seconds passed since the last refresh the shown
		// numbers are worked out and formatted again; a shown graph gets its
		// points again when a column was completed. with all, the hidden
		// parts too (the HUD editor's preview). the values that changed.
		std::uint32_t frame( float seconds, const perf_view_t& view, bool all = false ) noexcept;

		// the shown numbers and graphs now (an option changed); with all,
		// the hidden ones too (the HUD editor's preview).
		std::uint32_t refresh( const perf_view_t& view, bool all ) noexcept;

		// what the overlay shows; "" before it first showed.
		const char* text( perf_value_t value ) const noexcept;

		// the bound text's buffer and its size, for the HUD's model; null
		// and 0 for perf_value_t::count.
		char*       buffer( perf_value_t value ) noexcept;
		std::size_t capacity( perf_value_t value ) const noexcept;

		// the numbers whose width (readout_axis_t::m_fit, #1206) changed since
		// the last call, as perf_bit( ) bits: fps, frame time, low, and min
		// for the min / max pair, which fits as one text. then clears them.
		std::uint32_t take_widths( ) noexcept;

		// the numbers, fps to max, for the HUD's model to read their widths
		// from: fps, frame time, low, and min's for the min / max pair.
		const readout_axis_t* numbers( ) const noexcept {
			return m_numbers.data( );
		}

		// numbers formatted so far, so the tests can see a still overlay formats nothing.
		std::uint64_t formats( ) const noexcept {
			return m_formats;
		}

	private:
		std::uint32_t numbers( const perf_view_t& view, bool all, bool at_once ) noexcept;
		std::uint32_t graphs( const perf_view_t& view, bool all ) noexcept;
		void          fit( std::uint32_t changed, bool at_once ) noexcept;

		frame_ring_t                                    m_frames;
		GraphColumns                                    m_columns;
		double                                          m_since_refresh{ };
		double                                          m_clock{ };      // the frames' seconds, for the widths' hold
		double                                          m_narrow_at{ };  // the next width due to narrow; 0 for none
		std::uint32_t                                   m_widths{ };
		std::array< readout_axis_t, perf_number_count > m_numbers{ };  // fps, frame time, low, min, max
		char                                            m_frame_graph[ max_graph_columns + 1 ]{ };
		char                                            m_fps_graph[ max_graph_columns + 1 ]{ };
		std::uint64_t                                   m_formats{ };
	};
}

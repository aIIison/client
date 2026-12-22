#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>

namespace p2sr {

	// the clock every load measurement and cut uses: milliseconds on the
	// steady clock.
	inline double load_clock_ms( ) noexcept {
		return std::chrono::duration< double, std::milli >( std::chrono::steady_clock::now( ).time_since_epoch( ) ).count( );
	}

	// one load, from the moment it was asked for (p2sr_loads mark, or the
	// level shutting down when nothing marked it) to the first frame the
	// player controls. times are milliseconds from that start.
	struct load_record_t {
		static constexpr std::size_t max_map{ 64 };

		char          m_map[ max_map ]{ };     // the map that loaded
		double        m_level_end_ms{ -1 };    // the old level shut down (-1: it was never seen)
		double        m_map_loaded_ms{ -1 };   // the new map's entities are in
		double        m_level_start_ms{ -1 };  // the player can move: the load is over
		std::int32_t  m_start_tick{ -1 };      // the old level's tick at the mark (-1: unmarked)
		std::int32_t  m_load_tick{ -1 };       // and as the load began: its first loading frame or the shutdown (-1: unmarked)
		std::int32_t  m_level_end_tick{ -1 };  // and as it shut down, where the fullgame timer splits
		std::int32_t  m_map_loaded_tick{ };    // the new level's tick at map_loaded
		std::int32_t  m_level_start_tick{ };   // and at level_start, the fullgame timer's base
		std::int32_t  m_cm_start_tick{ -1 };   // the first cm_timer_start after level_start, or -1
		std::uint32_t m_frames{ };             // client frames that ran during the load
		bool          m_marked{ };             // started from p2sr_loads mark
	};

	// keeps the last loads, for p2sr_loads and the load benchmark
	// (scripts/bench.ps1 -Preset loads). every call is on the game thread and
	// none allocates; the clock is the caller's, in milliseconds.
	class LoadTrace {
	public:
		static constexpr std::size_t max_records{ 32 };

		// a load was asked for at now (p2sr_loads mark).
		void mark( double now, std::int32_t tick ) noexcept;

		void level_end( double now, std::int32_t tick ) noexcept;
		void map_loaded( double now, const char* map, std::int32_t tick ) noexcept;
		void level_start( double now, std::int32_t tick ) noexcept;
		void cm_timer_start( std::int32_t tick ) noexcept;

		// a client frame started at tick; loading: the game is drawing its
		// loading screen or isn't in the level. after a mark the old level
		// runs on for the frame the command landed in, as many ticks as the
		// frame's time holds (#207); the load begins at the first frame that
		// loads, or at the shutdown.
		void frame( std::int32_t tick, bool loading ) noexcept;

		// the records kept, oldest first; index 0 .. count( ) - 1.
		std::size_t count( ) const noexcept {
			return m_count < max_records ? m_count : max_records;
		}

		const load_record_t& record( std::size_t index ) const noexcept;

		// loads finished since the trace started; the benchmark waits for it to grow.
		std::size_t finished( ) const noexcept {
			return m_count;
		}

		void clear( ) noexcept;

	private:
		void begin( double now, bool marked ) noexcept;

		load_record_t m_records[ max_records ]{ };
		std::size_t   m_count{ };
		load_record_t m_current{ };
		double        m_start{ };
		bool          m_loading{ };  // m_current is open
		bool          m_cm_pending{ };
	};

	// one line for p2sr_loads: "<n> <map> total <ms> ...".
	void format_load_record( const load_record_t& record, std::size_t number, char* out, std::size_t size ) noexcept;

}

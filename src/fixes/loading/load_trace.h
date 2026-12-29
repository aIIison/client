#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>

namespace p2sr {

	// the clock every load is measured with, in milliseconds. it never jumps.
	inline double load_clock_ms( ) noexcept {
		return std::chrono::duration< double, std::milli >( std::chrono::steady_clock::now( ).time_since_epoch( ) )
		    .count( );
	}

	// one load, from when it was asked for (p2sr_loads mark, or the old level's end without one) to the
	// first frame the player controls. times are milliseconds from that start.
	struct load_record_t {
		static constexpr std::size_t max_map{ 64 };

		char   m_map[ max_map ]{ };     // the map that loaded
		double m_level_end_ms{ -1 };    // the old level shut down (-1: it was never seen)
		double m_map_loaded_ms{ -1 };   // the new map's entities are in
		double m_level_start_ms{ -1 };  // the player can move: the load is over

		// the old level's ticks: at the mark, as the load began (its first loading frame, or the shutdown) and as it
		// shut down, where the fullgame timer splits. the first two are -1 without a mark.
		std::int32_t m_start_tick{ -1 };
		std::int32_t m_load_tick{ -1 };
		std::int32_t m_level_end_tick{ -1 };

		// the new level's: at map_loaded, at level_start, which the fullgame timer counts from, and at the first
		// cm_timer_start after that, or -1.
		std::int32_t m_map_loaded_tick{ };
		std::int32_t m_level_start_tick{ };
		std::int32_t m_cm_start_tick{ -1 };

		std::uint32_t m_frames{ };  // client frames that ran during the load
		bool          m_marked{ };  // started from p2sr_loads mark
	};

	// keeps the last loads, for p2sr_loads and the load benchmark (scripts/bench.ps1 -Preset loads). game
	// thread only, and it never allocates. every now comes from load_clock_ms( ).
	class LoadTrace {
	public:
		static constexpr std::size_t max_records{ 32 };

		// a load was asked for (p2sr_loads mark).
		void mark( double now, std::int32_t tick ) noexcept;

		// what the load reaches, in this order.
		void level_end( double now, std::int32_t tick ) noexcept;
		void map_loaded( double now, const char* map, std::int32_t tick ) noexcept;
		void level_start( double now, std::int32_t tick ) noexcept;
		void cm_timer_start( std::int32_t tick ) noexcept;

		// a client frame started. loading: the loading screen is drawn, or the player isn't in the level.
		// after a mark the old level runs on through the frame the command came in, so the load begins at
		// the first frame that loads, or at the shutdown.
		void frame( std::int32_t tick, bool loading ) noexcept;

		// the kept loads, oldest first.
		std::size_t count( ) const noexcept {
			return m_count < max_records ? m_count : max_records;
		}

		const load_record_t& record( std::size_t index ) const noexcept;

		// every load that finished since the start. the benchmark waits for it to grow.
		std::size_t finished( ) const noexcept {
			return m_count;
		}

		void clear( ) noexcept;

	private:
		void begin( double now, bool marked ) noexcept;

		// a ring of finished loads, and how many there ever were.
		load_record_t m_records[ max_records ]{ };
		std::size_t   m_count{ };

		// the load that runs now.
		load_record_t m_current{ };
		double        m_start{ };
		bool          m_loading{ };
		bool          m_cm_pending{ };  // its cm_timer_start hasn't come yet
	};

	// one line for p2sr_loads: "<n> <map> total <ms> ...".
	void format_load_record( const load_record_t& record, std::size_t number, char* out, std::size_t size ) noexcept;

}

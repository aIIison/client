#pragma once

#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>

namespace p2sr {
	// the clock traces and the loading screen's timing read, in microseconds.
	inline std::int64_t steady_us( ) noexcept {
		return std::chrono::duration_cast< std::chrono::microseconds >(
		           std::chrono::steady_clock::now( ).time_since_epoch( ) )
		    .count( );
	}

	// one present of a trace, for the frame-by-frame log.
	struct present_frame_t {
		std::int32_t  m_us;       // from arming, microseconds
		std::uint16_t m_opacity;  // the traced screen's, per mille; 1000 is fully covered
		std::uint8_t  m_still;    // 1: it faded in over a still of the frame before it
		std::uint8_t  m_thread;   // 0 on the arming thread, 1 on another
	};

	// what a trace saw: every present between arm( ) and read( ).
	struct present_stats_t {
		std::uint32_t m_presents;

		// of them: gap frames, without the traced screen drawn fully opaque or over a still; ones with the
		// screen fading in over a still; and ones from another thread than the one that armed it.
		std::uint32_t m_uncovered;
		std::uint32_t m_stilled;
		std::uint32_t m_other_thread;

		// from arming to the first present, and to the first covered one; -1 without one.
		std::int64_t m_first_us;
		std::int64_t m_first_covered_us;

		std::int64_t m_max_interval_us;    // the longest time between two presents
		std::int64_t m_total_interval_us;  // from the first present to the last
	};

	// presented frames while a screen covers a load or the start: how often the UI presented, and whether that screen
	// was drawn on top, fully opaque, every time. Armed and read on the game thread; record( ) runs on whichever thread
	// presents, so every field is atomic and nothing locks. Times are microseconds of one steady clock.
	class PresentTrace {
	public:
		// the presents kept one by one, from the first.
		static constexpr std::size_t max_frames{ 1024 };

		// the opacity of a screen that covers everything, per mille.
		static constexpr std::uint16_t covered{ 1000 };

		void arm( std::int64_t now_us, std::uint32_t thread ) noexcept {
			// nothing is recorded while the fields start over.
			m_armed.store( false, std::memory_order_relaxed );
			m_start_us.store( now_us, std::memory_order_relaxed );
			m_thread.store( thread, std::memory_order_relaxed );
			m_presents.store( 0, std::memory_order_relaxed );
			m_uncovered.store( 0, std::memory_order_relaxed );
			m_stilled.store( 0, std::memory_order_relaxed );
			m_other_thread.store( 0, std::memory_order_relaxed );

			// -1: not yet.
			m_first_us.store( -1, std::memory_order_relaxed );
			m_first_covered_us.store( -1, std::memory_order_relaxed );
			m_last_us.store( -1, std::memory_order_relaxed );
			m_max_interval_us.store( 0, std::memory_order_relaxed );

			m_armed.store( true, std::memory_order_release );
		}

		void disarm( ) noexcept {
			m_armed.store( false, std::memory_order_release );
		}

		bool armed( ) const noexcept {
			return m_armed.load( std::memory_order_acquire );
		}

		// one present, with the traced screen's opacity in per mille and whether it was drawn over a still (UiBackend,
		// p2sr-open="still"): what shows then is the frame before and the screen, never what the engine drew.
		// one thread presents at a time (the device isn't multithreaded, docs/re/loading_thread.md), so only one
		// ever writes the fields.
		void record( std::int64_t now_us, std::uint16_t opacity, bool still, std::uint32_t thread ) noexcept {
			if( !armed( ) )
				return;

			const std::int64_t since = now_us - m_start_us.load( std::memory_order_relaxed );
			const bool         other = thread != m_thread.load( std::memory_order_relaxed );

			// the frame-by-frame log.
			const std::uint32_t index = m_presents.fetch_add( 1, std::memory_order_relaxed );
			if( index < max_frames ) {
				present_frame_t& kept = m_frames[ index ];
				kept.m_us             = static_cast< std::int32_t >( since );
				kept.m_opacity        = opacity;
				kept.m_still          = still ? 1 : 0;
				kept.m_thread         = other ? 1 : 0;
			}

			// did the screen cover what the engine drew?
			if( still )
				m_stilled.fetch_add( 1, std::memory_order_relaxed );

			if( opacity < covered && !still )
				m_uncovered.fetch_add( 1, std::memory_order_relaxed );
			else if( m_first_covered_us.load( std::memory_order_relaxed ) < 0 )
				m_first_covered_us.store( since, std::memory_order_relaxed );

			if( other )
				m_other_thread.fetch_add( 1, std::memory_order_relaxed );

			// how long after the one before it?
			const std::int64_t last = m_last_us.load( std::memory_order_relaxed );
			if( last < 0 )
				m_first_us.store( since, std::memory_order_relaxed );
			else if( since - last > m_max_interval_us.load( std::memory_order_relaxed ) )
				m_max_interval_us.store( since - last, std::memory_order_relaxed );

			m_last_us.store( since, std::memory_order_relaxed );
		}

		present_stats_t read( ) const noexcept {
			present_stats_t stats{ };
			stats.m_presents         = m_presents.load( std::memory_order_relaxed );
			stats.m_uncovered        = m_uncovered.load( std::memory_order_relaxed );
			stats.m_stilled          = m_stilled.load( std::memory_order_relaxed );
			stats.m_other_thread     = m_other_thread.load( std::memory_order_relaxed );
			stats.m_first_us         = m_first_us.load( std::memory_order_relaxed );
			stats.m_first_covered_us = m_first_covered_us.load( std::memory_order_relaxed );
			stats.m_max_interval_us  = m_max_interval_us.load( std::memory_order_relaxed );

			// from the first present to the last.
			const std::int64_t last   = m_last_us.load( std::memory_order_relaxed );
			stats.m_total_interval_us = last >= 0 && stats.m_first_us >= 0 ? last - stats.m_first_us : 0;

			return stats;
		}

		// a kept present: index below the presents read( ) counted and
		// max_frames. game thread, once the trace is disarmed.
		present_frame_t frame( std::size_t index ) const noexcept {
			return index < max_frames ? m_frames[ index ] : present_frame_t{ };
		}

	private:
		present_frame_t m_frames[ max_frames ]{ };

		// when the trace was armed, and on which thread.
		std::atomic_bool             m_armed{ };
		std::atomic< std::int64_t >  m_start_us{ };
		std::atomic< std::uint32_t > m_thread{ };

		// what it saw since, as in present_stats_t.
		std::atomic< std::uint32_t > m_presents{ };
		std::atomic< std::uint32_t > m_uncovered{ };
		std::atomic< std::uint32_t > m_stilled{ };
		std::atomic< std::uint32_t > m_other_thread{ };
		std::atomic< std::int64_t >  m_first_us{ -1 };
		std::atomic< std::int64_t >  m_first_covered_us{ -1 };
		std::atomic< std::int64_t >  m_last_us{ -1 };
		std::atomic< std::int64_t >  m_max_interval_us{ };
	};
}

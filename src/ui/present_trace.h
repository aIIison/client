#pragma once

#include <atomic>
#include <chrono>
#include <cstdint>

namespace p2sr {
	// the clock traces and the loading screen's timing read, in microseconds.
	inline std::int64_t steady_us( ) noexcept {
		return std::chrono::duration_cast< std::chrono::microseconds >( std::chrono::steady_clock::now( ).time_since_epoch( ) ).count( );
	}

	// what a trace saw: every present between arm( ) and read( ).
	struct present_stats_t {
		std::uint32_t m_presents;           // presents seen
		std::uint32_t m_uncovered;          // of them, without the traced screen drawn fully opaque
		std::uint32_t m_other_thread;       // of them, from a thread other than the one that armed it
		std::int64_t  m_first_us;           // from arming to the first present; -1 without one
		std::int64_t  m_first_covered_us;   // from arming to the first covered present; -1 without one
		std::int64_t  m_max_interval_us;    // the longest time between two presents
		std::int64_t  m_total_interval_us;  // from the first present to the last
	};

	// presented frames while a screen covers a load (#312): how often the UI
	// presented, and whether that screen was drawn on top, fully opaque, at
	// every present. armed and read on the game thread; record( ) runs on
	// whichever thread presents, so every field is atomic and nothing locks.
	// times are microseconds of one steady clock.
	class PresentTrace {
	public:
		void arm( std::int64_t now_us, std::uint32_t thread ) noexcept {
			m_armed.store( false, std::memory_order_relaxed );
			m_start_us.store( now_us, std::memory_order_relaxed );
			m_thread.store( thread, std::memory_order_relaxed );
			m_presents.store( 0, std::memory_order_relaxed );
			m_uncovered.store( 0, std::memory_order_relaxed );
			m_other_thread.store( 0, std::memory_order_relaxed );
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

		// one present. one thread presents at a time (the device isn't
		// multithreaded, docs/re/loading_thread.md), so the fields are only
		// ever written by one thread at once.
		void record( std::int64_t now_us, bool covered, std::uint32_t thread ) noexcept {
			if( !armed( ) )
				return;

			const std::int64_t since = now_us - m_start_us.load( std::memory_order_relaxed );
			m_presents.fetch_add( 1, std::memory_order_relaxed );
			if( !covered )
				m_uncovered.fetch_add( 1, std::memory_order_relaxed );
			else if( m_first_covered_us.load( std::memory_order_relaxed ) < 0 )
				m_first_covered_us.store( since, std::memory_order_relaxed );
			if( thread != m_thread.load( std::memory_order_relaxed ) )
				m_other_thread.fetch_add( 1, std::memory_order_relaxed );

			const std::int64_t last = m_last_us.load( std::memory_order_relaxed );
			if( last < 0 ) {
				m_first_us.store( since, std::memory_order_relaxed );
			} else if( since - last > m_max_interval_us.load( std::memory_order_relaxed ) ) {
				m_max_interval_us.store( since - last, std::memory_order_relaxed );
			}
			m_last_us.store( since, std::memory_order_relaxed );
		}

		present_stats_t read( ) const noexcept {
			present_stats_t stats{ };
			stats.m_presents          = m_presents.load( std::memory_order_relaxed );
			stats.m_uncovered         = m_uncovered.load( std::memory_order_relaxed );
			stats.m_other_thread      = m_other_thread.load( std::memory_order_relaxed );
			stats.m_first_us          = m_first_us.load( std::memory_order_relaxed );
			stats.m_first_covered_us  = m_first_covered_us.load( std::memory_order_relaxed );
			stats.m_max_interval_us   = m_max_interval_us.load( std::memory_order_relaxed );
			const std::int64_t last   = m_last_us.load( std::memory_order_relaxed );
			stats.m_total_interval_us = last >= 0 && stats.m_first_us >= 0 ? last - stats.m_first_us : 0;

			return stats;
		}

	private:
		std::atomic_bool             m_armed{ };
		std::atomic< std::int64_t >  m_start_us{ };
		std::atomic< std::uint32_t > m_thread{ };
		std::atomic< std::uint32_t > m_presents{ };
		std::atomic< std::uint32_t > m_uncovered{ };
		std::atomic< std::uint32_t > m_other_thread{ };
		std::atomic< std::int64_t >  m_first_us{ -1 };
		std::atomic< std::int64_t >  m_first_covered_us{ -1 };
		std::atomic< std::int64_t >  m_last_us{ -1 };
		std::atomic< std::int64_t >  m_max_interval_us{ };
	};
}

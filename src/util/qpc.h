#pragma once

#include <chrono>

namespace p2sr {

	// the monotonic counter every fix and the frame trace time with. std::chrono::steady_clock is
	// QueryPerformanceCounter on Windows (MSVC) and CLOCK_MONOTONIC on Linux, so this needs no OS call.
	class Qpc {
	public:
		using tick_t = long long;

		// read the current counter without converting units.
		static tick_t now( ) noexcept {
			return static_cast< tick_t >( std::chrono::steady_clock::now( ).time_since_epoch( ).count( ) );
		}

		// the counter's ticks per second.
		static tick_t frequency( ) noexcept {
			using period_t = std::chrono::steady_clock::period;
			return static_cast< tick_t >( period_t::den / period_t::num );
		}

		// convert counter ticks to milliseconds.
		static double milliseconds( tick_t ticks ) noexcept {
			return static_cast< double >( ticks ) * 1000.0 / static_cast< double >( frequency( ) );
		}

		// convert milliseconds to counter ticks.
		static tick_t ticks( double milliseconds ) noexcept {
			return static_cast< tick_t >( milliseconds * static_cast< double >( frequency( ) ) / 1000.0 );
		}
	};

	// measure one already-selected code path.
	class Stopwatch {
	public:
		explicit Stopwatch( bool enabled = true ) noexcept : m_begin{ enabled ? Qpc::now( ) : 0 } {
		}

		// return elapsed counter ticks.
		Qpc::tick_t elapsed( ) const noexcept {
			return m_begin ? Qpc::now( ) - m_begin : 0;
		}

		// return elapsed milliseconds.
		double elapsed_ms( ) const noexcept {
			return Qpc::milliseconds( elapsed( ) );
		}

	private:
		Qpc::tick_t m_begin;  // 0 when not measuring
	};

}

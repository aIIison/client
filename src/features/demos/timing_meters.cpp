#include "timing_meters.h"

#include <algorithm>
#include <cmath>

// measures the game's speed and its pauses from one frame to the next.
namespace p2sr::demos {
	// -- the speed --

	namespace {
		// -1 too slow, 1 too fast, 0 neither.
		int direction_of( double speed ) noexcept {
			if( speed < SpeedMeter::slowest )
				return -1;

			return speed > SpeedMeter::fastest ? 1 : 0;
		}

		bool further_off( const tick_span_t& window, const tick_span_t& worst, float interval ) noexcept {
			return std::abs( speed_of( window, interval ) - 1.0 ) > std::abs( speed_of( worst, interval ) - 1.0 );
		}
	}

	void SpeedMeter::start( std::int32_t level_tick ) noexcept {
		*this = { };
		level_started( level_tick );
	}

	void SpeedMeter::level_started( std::int32_t level_tick ) noexcept {
		m_sample_count  = 0;
		m_measured_from = level_tick + warm_up_ticks;
	}

	bool SpeedMeter::play( std::int32_t tick, double seconds, float interval, speed_departure_t& departure ) noexcept {
		// the game went back to an earlier tick: the level started over.
		if( m_sample_count > 0 && tick < m_samples[ m_sample_count - 1 ].m_tick ) {
			const bool ended = interrupt( departure );
			level_started( tick );

			return ended;
		}

		if( tick < m_measured_from )
			return false;

		// the first frame after an interruption is where the clock starts: its own time was before it.
		if( m_sample_count == 0 ) {
			begin_window( tick );
			return false;
		}

		m_seconds += seconds;
		m_total.m_seconds += seconds;

		const std::int32_t ticks = tick - m_samples[ m_sample_count - 1 ].m_tick;

		if( ticks == 0 )
			return false;

		m_total.m_ticks += ticks;
		add_sample( tick );

		// is there a whole window yet?
		const tick_span_t newest = window( );

		return newest.m_ticks >= window_ticks && judge( newest, interval, departure );
	}

	bool SpeedMeter::interrupt( speed_departure_t& departure ) noexcept {
		m_sample_count = 0;

		return end_departure( departure );
	}

	void SpeedMeter::begin_window( std::int32_t tick ) noexcept {
		if( m_total.m_ticks == 0 )
			m_total.m_after = tick;

		m_seconds      = 0.0;
		m_samples[ 0 ] = { tick, 0.0 };
		m_sample_count = 1;
	}

	void SpeedMeter::add_sample( std::int32_t tick ) noexcept {
		// one that is a window back or more is enough.
		std::size_t dropped = 0;

		while( dropped + 1 < m_sample_count && tick - m_samples[ dropped + 1 ].m_tick >= window_ticks )
			++dropped;

		std::copy( m_samples.begin( ) + dropped, m_samples.begin( ) + m_sample_count, m_samples.begin( ) );
		m_sample_count -= dropped;

		m_samples[ m_sample_count++ ] = { tick, m_seconds };
	}

	tick_span_t SpeedMeter::window( ) const noexcept {
		const sample_t& first = m_samples[ 0 ];
		const sample_t& last  = m_samples[ m_sample_count - 1 ];

		return { first.m_tick, last.m_tick - first.m_tick, last.m_seconds - first.m_seconds };
	}

	// the newest window goes on with the departure, ends it or starts one.
	bool SpeedMeter::judge( const tick_span_t& window, float interval, speed_departure_t& departure ) noexcept {
		const int  direction = direction_of( speed_of( window, interval ) );
		const bool ended     = direction != m_direction && end_departure( departure );

		if( direction == 0 )
			return ended;

		if( m_direction == 0 ) {
			m_direction = direction;
			m_since     = m_samples[ 0 ];
			m_departure = { window, window };
			++m_departures;
		}

		// it lasts up to here.
		m_departure.m_whole.m_ticks   = window.m_after + window.m_ticks - m_since.m_tick;
		m_departure.m_whole.m_seconds = m_seconds - m_since.m_seconds;

		if( further_off( window, m_departure.m_worst, interval ) )
			m_departure.m_worst = window;

		return ended;
	}

	bool SpeedMeter::end_departure( speed_departure_t& departure ) noexcept {
		if( m_direction == 0 )
			return false;

		departure   = m_departure;
		m_direction = 0;

		return true;
	}

	// -- a pause --

	void PauseMeter::frame( double seconds, const pause_counts_t& counts ) noexcept {
		// a new run's count starts again at 0.
		const bool new_run = counts.m_credited < m_last.m_credited;

		m_added.m_idle_ticks = counts.m_idle_ticks - m_last.m_idle_ticks;
		m_added.m_credited   = new_run ? counts.m_credited : counts.m_credited - m_last.m_credited;
		m_last               = counts;

		if( !m_going )
			return;

		m_part.m_seconds += seconds;
		m_part.m_idle_ticks += m_added.m_idle_ticks;
		m_part.m_credited += m_added.m_credited;
	}

	void PauseMeter::begin( std::int32_t tick, bool earlier ) noexcept {
		m_going = true;
		m_part  = { };

		m_part.m_tick    = tick;
		m_part.m_earlier = earlier;

		// it began within the last frame.
		m_part.m_idle_ticks = m_added.m_idle_ticks;
		m_part.m_credited   = m_added.m_credited;
	}

	void PauseMeter::end( ) noexcept {
		m_going = false;
	}

	void PauseMeter::split( ) noexcept {
		m_part.m_seconds    = 0.0;
		m_part.m_idle_ticks = 0;
		m_part.m_credited   = 0;
		m_part.m_earlier    = true;
	}
}

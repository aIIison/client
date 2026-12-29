#include "progress_bar.h"

#include <algorithm>
#include <cmath>

namespace p2sr::loading {
	bar_motion_t bar_motion( const bar_sample_t* samples, std::size_t count ) noexcept {
		bar_motion_t motion{ };

		if( !samples || count == 0 )
			return motion;

		// the screen shows a value from the step that brought it to the one
		// that changes it.
		std::int64_t moved_us = samples[ 0 ].m_us;
		std::size_t  index    = 1;
		for( ; index < count && samples[ index - 1 ].m_bar < 100.0f; ++index ) {
			const float step = samples[ index ].m_bar - samples[ index - 1 ].m_bar;
			if( step == 0.0f )
				continue;

			motion.m_max_step     = std::max< float >( motion.m_max_step, step );
			motion.m_max_still_us = std::max< std::int64_t >( motion.m_max_still_us, samples[ index ].m_us - moved_us );
			moved_us              = samples[ index ].m_us;
		}

		// a bar that never got full stood still until its last step.
		if( samples[ index - 1 ].m_bar < 100.0f )
			motion.m_max_still_us = std::max< std::int64_t >( motion.m_max_still_us,
			                                                  samples[ index - 1 ].m_us - moved_us );

		return motion;
	}

	void ProgressBar::start( float from, std::int64_t now_us ) noexcept {
		m_value        = std::min< float >( std::max< float >( from, 0.0f ), 100.0f );
		m_start_us     = now_us;
		m_sample_count = 0;
		carry_on( now_us );
	}

	void ProgressBar::carry_on( std::int64_t now_us ) noexcept {
		m_floor         = m_value;
		m_next          = m_value;
		m_stage_us      = now_us;
		m_step_us       = now_us;
		m_step_presents = uncounted_presents;
		m_finishing     = false;
	}

	void ProgressBar::reach( float percent, float next, std::int64_t now_us ) noexcept {
		if( m_finishing || percent < m_floor )
			return;

		// the same stage again: only the next one may move up.
		if( percent == m_floor ) {
			m_next = std::max< float >( m_next, std::min< float >( next, 100.0f ) );
			return;
		}

		m_floor    = std::min< float >( percent, 100.0f );
		m_next     = std::min< float >( std::max< float >( next, m_floor ), 100.0f );
		m_stage_us = now_us;
	}

	void ProgressBar::finish( std::int64_t now_us ) noexcept {
		if( m_finishing )
			return;

		m_finishing   = true;
		m_finish_from = m_value;
		m_finish_us   = now_us;
	}

	// from the stage reached towards the next, never all the way.
	float ProgressBar::estimate( std::int64_t now_us ) const noexcept {
		const float seconds = static_cast< float >( now_us - m_stage_us ) / 1000000.0f;
		return m_floor + ( m_next - m_floor ) * ( 1.0f - std::exp( -seconds / creep_seconds ) );
	}

	// a step of the way to the estimate, or no move when the bar is there.
	float ProgressBar::following( std::int64_t now_us, float seconds ) const noexcept {
		const float target = estimate( now_us );
		if( target <= m_value )
			return m_value;

		const float share = 1.0f - std::exp( -3.0f * seconds / follow_seconds );
		return m_value + std::min< float >( ( target - m_value ) * share, max_step );
	}

	// a slow frame after the finish still steps no more than max_step.
	float ProgressBar::gliding( std::int64_t now_us ) const noexcept {
		const float glide  = static_cast< float >( now_us - m_finish_us ) / 1000000.0f / finish_seconds;
		const float target = glide >= 1.0f ? 100.0f : m_finish_from + ( 100.0f - m_finish_from ) * glide;

		return std::min< float >( target, m_value + max_step );
	}

	bool ProgressBar::advance( std::int64_t now_us, std::uint32_t presents ) noexcept {
		if( !due( now_us ) )
			return false;

		// the last step isn't on screen yet.
		if( presents != uncounted_presents && presents == m_step_presents )
			return false;

		// how long since the last step; an engine stall counts as a short one.
		const float elapsed = static_cast< float >( now_us - m_step_us ) / 1000000.0f;
		const float seconds = std::min< float >( elapsed, max_step_seconds );
		m_step_us           = now_us;

		// the bar only moves forward.
		const float value = m_finishing ? gliding( now_us ) : following( now_us, seconds );
		if( value <= m_value )
			return false;

		m_value         = std::min< float >( value, 100.0f );
		m_step_presents = presents;

		return true;
	}

	void ProgressBar::sample( std::int64_t now_us, std::int32_t stage ) noexcept {
		if( m_sample_count < max_bar_samples )
			m_samples[ m_sample_count++ ] = { static_cast< std::int32_t >( now_us - m_start_us ), m_value, stage };
	}
}

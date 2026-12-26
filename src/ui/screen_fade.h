#pragma once

#include <cmath>

// a screen's opacity as it fades in when it opens and out when it closes.
namespace p2sr {
	// how long a screen takes to fade all the way in or out: short
	// enough that menus still feel instant.
	inline constexpr double screen_fade_seconds{ 0.12 };

	// UiBackend applies the opacity to the screen's document. times are in seconds. a new fade starts at 0, a closed
	// screen.
	struct screen_fade_t {
		float  m_from{ };
		float  m_to{ };
		double m_start{ };
		double m_length{ };

		// fade towards target (1 shown, 0 gone) from now. one that turns round midway (a closing screen
		// opened again) starts from where it is and keeps the same speed.
		void start( float target, double now ) noexcept {
			m_from   = opacity( now );
			m_to     = target;
			m_start  = now;
			m_length = screen_fade_seconds * std::fabs( static_cast< double >( m_to - m_from ) );
		}

		// towards target from now over the whole fade time, however far it
		// goes, as a CSS transition does: a HUD element's style.
		void tween( float target, double now ) noexcept {
			m_from   = opacity( now );
			m_to     = target;
			m_start  = now;
			m_length = screen_fade_seconds;
		}

		// at target from now on, without a fade.
		void settle( float target, double now ) noexcept {
			m_from   = target;
			m_to     = target;
			m_start  = now;
			m_length = 0.0;
		}

		bool done( double now ) const noexcept {
			return now >= m_start + m_length;
		}

		// stay at an opacity for one fade time from now: a page drawn under
		// the one that fades in over it, at what it showed when the
		// switch began.
		void hold( float at, double now ) noexcept {
			m_from   = at;
			m_to     = at;
			m_start  = now;
			m_length = screen_fade_seconds;
		}

		// eased out: the screen arrives quickly and settles.
		float opacity( double now ) const noexcept {
			if( done( now ) )
				return m_to;

			// how far through the fade we are, slowing towards the end.
			const double share = now <= m_start ? 0.0 : ( now - m_start ) / m_length;
			const double eased = 1.0 - ( 1.0 - share ) * ( 1.0 - share );

			return m_from + static_cast< float >( ( m_to - m_from ) * eased );
		}
	};
}

#pragma once

#include <RmlUi/Core/Core.h>
#include <RmlUi/Core/SystemInterface.h>
#include <RmlUi/Core/Tween.h>

#include <algorithm>
#include <cmath>

// a length on its way from one size to another. whoever owns it asks for it each frame and sets it. it takes
// the place of RmlUi's animations where the length is put back at the end: those still write their last value then.
namespace p2sr {
	class LengthMotion {
	public:
		LengthMotion( ) = default;

		explicit LengthMotion( double seconds ) noexcept : m_seconds( seconds ) {
		}

		static double now( ) {
			return Rml::GetSystemInterface( )->GetElapsedTime( );
		}

		// sets out from where it is.
		void go( float to ) {
			m_from    = m_shown;
			m_to      = to;
			m_started = now( );
			m_moving  = true;
		}

		// it goes on to another length in the time that is left.
		void aim( float to ) noexcept {
			m_to = to;
		}

		// is there at once.
		void stay( float length ) noexcept {
			m_shown  = length;
			m_to     = length;
			m_moving = false;
		}

		// where it is by now.
		float advance( ) {
			const double passed = m_moving ? std::min( ( now( ) - m_started ) / m_seconds, 1.0 ) : 1.0;

			m_moving = passed < 1.0;
			m_shown  = m_moving ? m_from + ( m_to - m_from ) * tween( static_cast< float >( passed ) ) : m_to;
			return m_shown;
		}

		// the same in whole pixels until it is there. a new size means a new layout, so there is no more than one for
		// each pixel, however high the frame rate.
		float advance_by_pixels( ) {
			const float length = advance( );
			return m_moving ? std::round( length ) : length;
		}

		float to( ) const noexcept {
			return m_to;
		}

		float shown( ) const noexcept {
			return m_shown;
		}

		bool moving( ) const noexcept {
			return m_moving;
		}

	private:
		static inline const Rml::Tween tween{ Rml::Tween::Quadratic, Rml::Tween::Out };

		double m_seconds{ 0.2 };
		float  m_from{ };
		float  m_to{ };
		float  m_shown{ };
		double m_started{ };
		bool   m_moving{ };
	};
}

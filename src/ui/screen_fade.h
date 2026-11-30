#pragma once

#include <algorithm>

namespace p2sr {
	// a screen's fade in and out (#260): its opacity moves toward shown or
	// hidden at a fixed rate, so a screen closed half way through its fade
	// in fades back out from where it is. Advanced only while it moves.
	class ScreenFade {
	public:
		// a full fade: short enough that a menu still feels instant.
		static constexpr float seconds{ 0.12f };

		void show( ) noexcept {
			m_target = 1.0f;
		}

		void hide( ) noexcept {
			m_target = 0.0f;
		}

		// move by elapsed seconds; true while it still has further to go.
		bool step( float elapsed ) noexcept {
			const float delta = std::max( elapsed, 0.0f ) / seconds;
			m_level           = m_target > m_level ? std::min( m_target, m_level + delta ) : std::max( m_target, m_level - delta );
			return moving( );
		}

		bool moving( ) const noexcept {
			return m_level != m_target;
		}

		// on screen: shown, or still fading out.
		bool drawn( ) const noexcept {
			return m_level > 0.0f || m_target > 0.0f;
		}

		// eased (smoothstep), so it starts and ends gently.
		float opacity( ) const noexcept {
			return m_level * m_level * ( 3.0f - 2.0f * m_level );
		}

	private:
		float m_level{ };   // 0 hidden .. 1 shown, linear in time
		float m_target{ };  // where it is going
	};
}

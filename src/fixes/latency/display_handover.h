#pragma once

#include "display_hooks.h"

namespace p2sr {

	// p2boost's Plugin installs its display adjustments right before the fixes
	// and hands them over at once. in the client the fixes install on the
	// first frame and the display adjustments attach once the render hook
	// draws, usually a few frames later and at most the same frame before:
	// whichever comes second hands them over, once. display adjustments that
	// never attach are handed over as null, so the fixes that need them say
	// why they stay off.
	class DisplayHandover {
	public:
		// the fixes installed. true when the display came first: hand it
		// over now.
		bool fixes_installed( ) noexcept {
			m_fixes = true;
			return settle( );
		}

		// the display adjustments attached (display), or never will (null);
		// only the first call counts. true when the fixes came first: hand
		// it over now.
		bool display_known( DisplayHooks* display ) noexcept {
			if( m_known )
				return false;

			m_display = display;
			m_known   = true;

			return settle( );
		}

		// what was handed over: null before the hand-over, or when the
		// display adjustments never attached.
		DisplayHooks* display( ) const noexcept {
			return m_handed ? m_display : nullptr;
		}

		// the fixes or the display adjustments came out: nothing is handed
		// over any more.
		void reset( ) noexcept {
			*this = DisplayHandover{ };
		}

	private:
		bool settle( ) noexcept {
			if( !m_fixes || !m_known || m_handed )
				return false;

			m_handed = true;
			return true;
		}

		DisplayHooks* m_display{ };
		bool          m_fixes{ };
		bool          m_known{ };
		bool          m_handed{ };
	};

}

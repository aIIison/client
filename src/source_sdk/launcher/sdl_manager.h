#pragma once

#include "virtual.h"

#include <cstddef>
#include <cstdint>

namespace p2sr::sdk {

	// the launcher's SDL manager on Linux (launcher.so 279807f4…, docs/re/raw_mouse.md): the mouse's movement since the
	// game last read it.
	struct CSDLMgr {
		// the whole of GetMouseDelta, which shows where the sums are.
		static constexpr const char* get_mouse_delta_code{
		    "8B 44 24 04 66 0F EF C0 8B 54 24 08 F3 0F 2A 40 24 F3 0F 59 80 D0 00 00 00 F3 0F 2C C8 66 0F EF C0 89 0A "
		    "8B 54 24 0C F3 0F 2A 40 28 F3 0F 59 80 D4 00 00 00 F3 0F 2C C8 89 0A C7 40 28 00 00 00 00 C7 40 24 00 00 "
		    "00 00 C3" };

		union {
			// hands the sums out, scaled, and zeroes them.
			Virtual< void( int* x, int* y ), linux_only, on_linux( 21 ) > GetMouseDelta;

			std::uint8_t m_pad0[ 0x24 ];
		};

		int m_nMouseX;  // the sums, to which the event pump adds each SDL_MOUSEMOTION
		int m_nMouseY;
	};
	static_assert( offsetof( CSDLMgr, m_nMouseX ) == 0x24 );
	static_assert( offsetof( CSDLMgr, m_nMouseY ) == 0x28 );

}

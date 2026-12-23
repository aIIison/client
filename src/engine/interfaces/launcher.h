#pragma once

#include <cstddef>
#include <cstdint>

namespace p2sr::sdk {
	// the launcher's SDL manager on Linux (launcher.so 279807f4…, docs/re/raw_mouse.md): the mouse's movement since the
	// game last read it.
	struct CSDLMgr {
		static constexpr std::size_t get_mouse_delta_slot{ 21 };  // hands the sums out, scaled, and zeroes them

		std::uint8_t m_pad0[ 0x24 ];
		int          m_nMouseX;  // the sums, to which the event pump adds each SDL_MOUSEMOTION
		int          m_nMouseY;
	};
	static_assert( offsetof( CSDLMgr, m_nMouseX ) == 0x24 );
	static_assert( offsetof( CSDLMgr, m_nMouseY ) == 0x28 );
}

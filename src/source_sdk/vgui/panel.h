#pragma once

#include "interface.h"
#include "on_linux.h"
#include "virtual.h"

#include <cstdint>

namespace p2sr::sdk {

	// a panel's handle, as IPanel's methods take it.
	using VPANEL = std::uintptr_t;

	// VGUI_Panel009 (vgui2): a panel tree's methods by handle. GCC gives its virtual destructor two slots, so every
	// slot is one further on Linux (docs/re/frontend.md).
	class IPanel final : public Interface {
	public:
		static constexpr const char* version{ "VGUI_Panel009" };

		union {
			Virtual< void( VPANEL panel, bool visible ), 14, on_linux( 15 ) > SetVisible;
			Virtual< bool( VPANEL panel ), 15, on_linux( 16 ) >               IsVisible;
			Virtual< int( VPANEL panel ), 17, on_linux( 18 ) >                GetChildCount;
			Virtual< VPANEL( VPANEL panel, int index ), 18, on_linux( 19 ) >  GetChild;
			Virtual< const char*( VPANEL panel ), 36, on_linux( 37 ) >        GetName;
		};
	};
	static_assert( sizeof( IPanel ) == 1, "nothing may stand before a Virtual" );

}

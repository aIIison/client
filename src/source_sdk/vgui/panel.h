#pragma once

#include "interface.h"
#include "virtual.h"

#include <cstdint>

namespace p2sr::sdk {

	// a panel's handle, as IPanel's methods take it.
	using VPANEL = std::uintptr_t;

	// VGUI_Panel009 (vgui2): a panel tree's methods by handle (docs/re/frontend.md).
	class IPanel final : public Interface {
	public:
		static constexpr const char* version{ "VGUI_Panel009" };

		using VirtualDtor::Virtual;

		union {
			Virtual< void( VPANEL panel, bool visible ), 14 > SetVisible;
			Virtual< bool( VPANEL panel ), 15 >               IsVisible;
			Virtual< int( VPANEL panel ), 17 >                GetChildCount;
			Virtual< VPANEL( VPANEL panel, int index ), 18 >  GetChild;
			Virtual< const char*( VPANEL panel ), 36 >        GetName;
		};
	};
	static_assert( sizeof( IPanel ) == 1, "nothing may stand before a Virtual" );

}

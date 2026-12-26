#pragma once

#include "interface.h"
#include "virtual.h"

#include <cstdint>

namespace p2sr::sdk {

	// how an entity is drawn, and no effect on it (const.h). alpha counts in every render mode but the normal one.
	inline constexpr int kRenderNormal{ 0 };
	inline constexpr int kRenderTransTexture{ 2 };
	inline constexpr int kRenderFxNone{ 0 };

	// what the client draws an entity's alpha through, as in the public SDK. nothing in it is networked
	// (docs/re/coop_campaign.md).
	class IClientAlphaProperty final : public Interface {
	public:
		union {
			Virtual< void( std::uint8_t alpha ), 1 >                                       SetAlphaModulation;
			Virtual< void( int effect, int render_mode, float start, float duration ), 2 > SetRenderFX;
		};
	};
	static_assert( sizeof( IClientAlphaProperty ) == 1, "nothing may stand before a Virtual" );

}

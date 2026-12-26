#pragma once

#include "interface.h"
#include "virtual.h"

namespace p2sr::sdk {

	// VEngineRenderView013: what the client draws a view through (docs/re/coop_campaign.md).
	class IVRenderView final : public Interface {
	public:
		static constexpr const char* version{ "VEngineRenderView013" };

		union {
			// how solid the models drawn next are: 1 solid, 0 unseen.
			Virtual< void( float blend ), 4 > SetBlend;
			Virtual< float( ), 5 >            GetBlend;
		};
	};
	static_assert( sizeof( IVRenderView ) == 1, "nothing may stand before a Virtual" );

}

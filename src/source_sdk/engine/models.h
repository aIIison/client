#pragma once

#include "interface.h"
#include "virtual.h"

#include <cstdint>

namespace p2sr::sdk {

	class IClientRenderable;
	class IMaterial;

	// VEngineModel016: passes a model's instance on when a ragdoll takes its place, and sets the material every
	// model drawn next is drawn with.
	class IVModelRender final : public Interface {
	public:
		static constexpr const char* version{ "VEngineModel016" };

		union {
			// every model is drawn in material, whatever its own are, until this is called again with null. type 0 is
			// the plain override. it hands both to the studio renderer (docs/re/ghost.md).
			Virtual< void( IMaterial* material, int type ), 1 > ForcedMaterialOverride;

			// gives a model's instance to another renderable. false when it couldn't.
			Virtual< bool( std::uint16_t handle, IClientRenderable* renderable ), 7 > ChangeInstance;
		};
	};
	static_assert( sizeof( IVModelRender ) == 1, "nothing may stand before a Virtual" );

	// VModelInfoClient004: models by precache index.
	class IVModelInfoClient final : public Interface {
	public:
		static constexpr const char* version{ "VModelInfoClient004" };

		// each a slot later on Linux, after GCC's second destructor.
		union {
			Virtual< const void*( int index ), 1, on_linux( 2 ) > GetModel;

			// 0 or less for a model the map didn't precache.
			Virtual< int( const char* name ), 2, on_linux( 3 ) > GetModelIndex;

			// the model's file name, models/... .mdl; "?" for a null model.
			Virtual< const char*( const void* model ), 3, on_linux( 4 ) > GetModelName;
		};
	};
	static_assert( sizeof( IVModelInfoClient ) == 1, "nothing may stand before a Virtual" );

}

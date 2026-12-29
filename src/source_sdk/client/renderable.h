#pragma once

#include "interface.h"
#include "linux_build.h"
#include "virtual.h"

#include <cstddef>

namespace p2sr::sdk {

	// what DrawModel is asked for (studio.h): the model itself, and into a light's shadow map.
	inline constexpr int STUDIO_RENDER{ 0x1 };
	inline constexpr int STUDIO_SHADOWDEPTHTEXTURE{ 0x40000000 };

	// what the client draws an entity through. its slots are the same on both compilers (docs/re/viewmodel.md).
	class IClientRenderable final : public Interface {
	public:
		static constexpr std::size_t slot_count{ 45 };

		// what stands in front of its method table: MSVC's type data, or GCC's and the way to the whole object.
		static constexpr std::size_t words_before_table( ) noexcept {
			return os::linux_build ? 2 : 1;
		}

		union {
			// the engine's model_t; null without one.
			Virtual< const void*( ), 8 > GetModel;

			Virtual< int( int flags, const void* instance ), 9 > DrawModel;

			// with one the game draws the model in a batch of models, and never calls its DrawModel.
			Virtual< void*( ), 44 > GetClientModelRenderable;
		};
	};
	static_assert( sizeof( IClientRenderable ) == 1, "nothing may stand before a Virtual" );

}

#pragma once

#include "client/entities.h"
#include "client/renderable.h"
#include "game_modules.h"
#include "global.h"
#include "interface.h"
#include "linux_build.h"
#include "tier1.h"
#include "virtual.h"

#include <cstddef>
#include <cstdint>

// the client's temporary models (docs/re/ghost.md).
namespace p2sr::sdk {

	// what the client draws an entity's alpha through, as in the public SDK.
	class IClientAlphaProperty final : public Interface {
	public:
		union {
			Virtual< void( std::uint8_t alpha ), 1 >                                       SetAlphaModulation;
			Virtual< void( int effect, int render_mode, float start, float duration ), 2 > SetRenderFX;
		};
	};
	static_assert( sizeof( IClientAlphaProperty ) == 1, "nothing may stand before a Virtual" );

	// one of the models.
	class C_LocalTempEntity final : public C_BaseAnimating {
	public:
		union {
			Virtual< IClientAlphaProperty*( ), 9, on_linux( 10 ) > GetClientAlphaProperty;
		};

		// the part the client draws it through.
		IClientRenderable& renderable( ) noexcept {
			return field< IClientRenderable >( 4 );
		}

		// when the game takes it away.
		float& die( ) noexcept {
			return field< float >( os::linux_build ? 0xdb8 : 0xdd0 );
		}
	};
	static_assert( sizeof( C_LocalTempEntity ) == 1, "nothing may stand before a Virtual" );

	// all of them.
	class CTempEnts final : public Interface {
	public:
		union {
			Virtual< C_LocalTempEntity*( const void* model, const vector_t& origin, const vector_t& angles,
			                             const vector_t& velocity, float life, int flags ),
			         11, on_linux( 12 ) >
			    SpawnTempModel;
		};

		// a list of C_LocalTempEntity*.
		const CUtlLinkedList& m_TempEnts( ) noexcept {
			return field< CUtlLinkedList >( 52 );
		}
	};
	static_assert( sizeof( CTempEnts ) == 1, "nothing may stand before a Virtual" );

	// the client's effect of a crossbow bolt names it.
	inline constexpr Global< CTempEnts* > tempents{ client, "83 79 14 01 8B 0D [? ? ? ?] F3 0F 59 CB F3 0F 59 D3 7E 6A",
	                                                on_linux( "83 78 14 01 F3 0F 59 D8 A1 [? ? ? ?] F3 0F 10 4B 08" ) };

}

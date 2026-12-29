#pragma once

#include "client/entities.h"
#include "game_modules.h"
#include "global.h"
#include "interface.h"
#include "linux_build.h"
#include "tier1/utl_containers.h"
#include "virtual.h"

#include <cstddef>
#include <cstdint>

// the client's temporary models (docs/re/ghost.md).
namespace p2sr::sdk {

	// a model's flags: its time of death doesn't end it (tempent.h).
	inline constexpr int FTENT_NEVERDIE{ 0x00400000 };

	// one of the models.
	class C_LocalTempEntity final : public C_BaseAnimating {
	public:
		// when the game takes it away.
		float& die( ) noexcept {
			return field< float >( os::linux_build ? 0xdb8 : 0xdd0 );
		}
	};

	// all of them.
	class CTempEnts final : public Interface {
	public:
		using VirtualDtor::Virtual;

		union {
			Virtual< C_LocalTempEntity*( const void* model, const vector_t& origin, const vector_t& angles, const vector_t& velocity, float life, int flags ), 11 > SpawnTempModel;
		};

		// a list of C_LocalTempEntity*.
		const CUtlLinkedList& m_TempEnts( ) noexcept {
			return field< CUtlLinkedList >( 52 );
		}
	};
	static_assert( sizeof( CTempEnts ) == 1, "nothing may stand before a Virtual" );

	// the client's effect of a crossbow bolt names it.
	inline constexpr Global< CTempEnts* > tempents{
	    client,
	    "83 79 14 01 8B 0D [? ? ? ?]",
	    "01 F3 0F 59 D8 A1 [? ? ? ?] F3",
	};

}

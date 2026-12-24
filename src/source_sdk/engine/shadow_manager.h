#pragma once

#include "function.h"
#include "game_modules.h"
#include "interface.h"
#include "material_buckets.h"
#include "tier1.h"
#include "virtual.h"

#include <cstddef>
#include <cstdint>

namespace p2sr::sdk {

	// the engine's shadows, by handle.
	class IShadowMgr final : public Interface {
	public:
		union {
			// the client's BuildFlashlight asks this before it enumerates any leaf. when it is set, and with a
			// condition on the render context, it projects the light without receivers. a projection built in one mode
			// is only valid in it.
			Virtual< bool( ), 29 > LeaflessFlashlightMode;
		};
	};
	static_assert( sizeof( IShadowMgr ) == 1, "nothing may stand before a Virtual" );

	// the engine's state of one flashlight, only its world surface buckets. the list holding the states steps
	// its nodes by 0x300 bytes.
	struct alignas( 16 ) FlashlightInfo_t {
		std::uint8_t      m_unknown_000[ 0x240 ];
		CMaterialsBuckets m_MaterialBuckets;
		std::uint8_t      m_unknown_290[ 0x60 ];
	};

	using flashlight_node_t = UtlLinkedListElem_t< FlashlightInfo_t >;

	static_assert( offsetof( FlashlightInfo_t, m_MaterialBuckets ) == 0x240, "FlashlightInfo_t ABI changed" );
	static_assert( offsetof( flashlight_node_t, m_Next ) == 0x2f2, "FlashlightInfo_t ABI changed" );
	static_assert( sizeof( flashlight_node_t ) == 0x300, "FlashlightInfo_t ABI changed" );

	// the engine's CShadowMgr, the fields its flashlight bucket clear reads.
	struct CShadowMgr {
		// empties the material buckets of every flashlight: 1 and 2 are its calls of RemoveAll for a bucket's elements
		// and for its sort ids. Windows only: Linux has it inside two other functions (docs/re/fixes.md).
		static inline Function< void( CShadowMgr* manager ) > ClearAllFlashlightMaterialBuckets{
		    engine,
		    "53 8B D9 80 BB B8 41 01 00 00 | 75 59 0F B7 83 9C 41 01 00 B9 FF FF 00 00 66 3B C1 74 48 8B 8B 90 41 01 "
		    "00 56 57 0F B7 C0 8D 34 40 C1 E6 08 FF 84 31 8C 02 00 00 8D BC 31 40 02 00 00 8D 4F 30 [1: E8 ? ? ? ?] 8B "
		    "CF [2: E8 ? ? ? ?] 8B 8B 90 41 01 00 0F B7 84 31 F2 02 00 00 BA FF FF 00 00 66 3B C2 75 C2 5F 5E 5B C3",
		    on_linux( nullptr ) };

		std::uint8_t   m_unknown_00000[ 0x14190 ];
		CUtlLinkedList m_FlashlightStates;  // of FlashlightInfo_t
		std::uint8_t   m_unknown_141ac[ 0xc ];
		bool           m_bSinglePassFlashlight;
	};

	static_assert( offsetof( CShadowMgr, m_FlashlightStates ) == 0x14190, "CShadowMgr ABI changed" );
	static_assert( offsetof( CShadowMgr, m_bSinglePassFlashlight ) == 0x141b8, "CShadowMgr ABI changed" );

}

#pragma once

#include "function.h"
#include "game_modules.h"
#include "interface.h"
#include "linux_build.h"
#include "engine/material_buckets.h"
#include "tier1/utl_containers.h"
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
		static inline Method< void( CShadowMgr* manager ) > ClearAllFlashlightMaterialBuckets{
		    engine,
		    "53 8B D9 80 BB B8 41 01 00 00 | 75 59 0F B7 83 9C 41 01 00 B9 FF FF 00 00 66 3B C1 74 48 8B 8B 90 41 01 00 56 57 0F B7 C0 8D 34 40 C1 E6 08 FF 84 31 8C 02 00 00 8D BC 31 40 02 00 00 8D 4F 30 [1: E8 ? ? ? ?] 8B CF [2: E8 ? ? ? ?] 8B 8B 90 41 01 00 0F B7 84 31 F2 02 00 00 BA FF FF 00 00 66 3B C2 75 C2 5F 5E 5B C3",
		    nullptr,
		};

		// Linux has ClearAllFlashlightMaterialBuckets only inside two others, at their ends, with the shadow manager in
		// ebx. this is the first of the two copies, with its calls of RemoveAll for the elements and for the sort ids.
		static constexpr Signature first_clear_copy{
		    engine,
		    nullptr,
		    "75 58 0F B7 93 9C 41 01 00 66 83 FA FF 74 4B 8B 83 90 41 01 00 0F B7 D2 83 EC 0C 8D 34 52 C1 E6 08 01 F0 83 80 8C 02 00 00 01 8D B8 40 02 00 00 05 70 02 00 00 50 [1: E8 ? ? ? ?] 89 3C 24 [2: E8 ? ? ? ?]",
		};

		// the other copy of the function on Linux.
		static constexpr Signature second_clear_copy{
		    engine,
		    nullptr,
		    "80 BB B8 41 01 00 00 75 55 0F B7 93 9C 41 01 00 66 83 FA FF 74 48 8D 76 00 0F B7 D2 83 EC 0C 8D 34 52 C1 E6 08 01 F0 83 80 8C 02 00 00 01 8D B8 40 02 00 00 05 70 02 00 00 50 E8 ? ? ? ? 89 3C 24 E8 ? ? ? ?",
		};

		// a CUtlLinkedList's RemoveAll, for each of a bucket's two lists: they differ in the size of a node.
		static inline Method< void( CUtlLinkedList* elements ) > RemoveAllElements{
		    os::linux_build ? first_clear_copy.mark( 1 ) : ClearAllFlashlightMaterialBuckets.mark( 1 ) };
		static inline Method< void( CUtlLinkedList* sort_ids ) > RemoveAllSortIDs{
		    os::linux_build ? first_clear_copy.mark( 2 ) : ClearAllFlashlightMaterialBuckets.mark( 2 ) };

		// where each copy ends.
		static Address end_of_first( Address copy ) noexcept {
			return copy.add( 0x5a );
		}

		static Address end_of_second( Address copy ) noexcept {
			return copy.add( 0x5e );
		}

		std::uint8_t   m_unknown_00000[ 0x14190 ];
		CUtlLinkedList m_FlashlightStates;  // of FlashlightInfo_t
		std::uint8_t   m_unknown_141ac[ 0xc ];
		bool           m_bSinglePassFlashlight;
	};

	static_assert( offsetof( CShadowMgr, m_FlashlightStates ) == 0x14190, "CShadowMgr ABI changed" );
	static_assert( offsetof( CShadowMgr, m_bSinglePassFlashlight ) == 0x141b8, "CShadowMgr ABI changed" );

}

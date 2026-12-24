#pragma once

#include "function.h"
#include "game_modules.h"
#include "interface.h"
#include "material_buckets.h"
#include "tier1.h"

#include <cstddef>
#include <cstdint>

namespace p2sr::sdk {

	// the engine's shadows, by handle. the stock depth selector passes (handle, null, 0) to
	// set_flashlight_depth_texture_slot for every light it culls, so a culled light never samples a depth slot reused
	// this frame.
	class IShadowMgr final : public Interface {
	public:
		static constexpr std::size_t set_flashlight_depth_texture_slot{ 19 };
		static constexpr std::size_t get_flashlight_state_slot{ 20 };

		static constexpr std::size_t leafless_flashlight_mode_slot{ 29 };

		// the client's BuildFlashlight asks this before it enumerates any leaf. when it is set, and with a condition on
		// the render context, it projects the light without receivers. a projection built in one mode is only valid in
		// it.
		bool LeaflessFlashlightMode( ) {
			return call_virtual< bool >( this, leafless_flashlight_mode_slot );
		}
	};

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
		std::uint8_t   m_unknown_00000[ 0x14190 ];
		CUtlLinkedList m_FlashlightStates;  // of FlashlightInfo_t
		std::uint8_t   m_unknown_141ac[ 0xc ];
		bool           m_bSinglePassFlashlight;
	};

	static_assert( offsetof( CShadowMgr, m_FlashlightStates ) == 0x14190, "CShadowMgr ABI changed" );
	static_assert( offsetof( CShadowMgr, m_bSinglePassFlashlight ) == 0x141b8, "CShadowMgr ABI changed" );

	// the client's ClientShadow_t, list links included (docs/re/fixes.md).
	struct ClientShadow_t {
		std::uint8_t  m_unknown_00[ 0xa0 ];
		std::uint32_t m_hTargetEntity;
		std::uint8_t  m_unknown_a4[ 0x70 ];

		// with a target, BuildFlashlight walks that entity's live child hierarchy instead of the leaf system.
		bool targets_entity( ) const noexcept {
			// no entity's handle.
			return m_hTargetEntity != 0xffffffffu;
		}
	};

	static_assert( offsetof( ClientShadow_t, m_hTargetEntity ) == 0xa0, "ClientShadow_t ABI changed" );
	static_assert( sizeof( ClientShadow_t ) == 0x114, "ClientShadow_t ABI changed" );

	class IClientRenderable;

	// what a shadow falls on.
	enum class ShadowReceiver_t : int {
		brush_model  = 0,
		static_prop  = 1,
		studio_model = 2,
	};

	// the client's CClientShadowMgr: its shadows by handle, and the depth textures flashlights draw into.
	struct CClientShadowMgr {
		// gives a shadow to what it touches (docs/re/viewmodel.md).
		static inline Function< void( CClientShadowMgr* manager, std::uint16_t handle, IClientRenderable* renderable,
		                              ShadowReceiver_t type ) >
		    AddShadowToReceiver{ client, "55 8B EC 51 53 56 57 | 0F B7 7D 08 69 FF 14 01 00 00 03 79 2C",
		                         on_linux( "55 89 E5 57 56 53 | 83 EC 44 8B 45 0C 8B 5D 08 8B 55 14 8B 75 10 89 45 C8 "
		                                   "0F B7 C0 8B 7B 2C 89 45 D4 69 C0 14 01 00 00" ) };

		void*               m_vmt;
		std::uint8_t        m_unknown_004[ 0x28 ];
		ClientShadow_t*     m_Shadows;
		std::uint8_t        m_unknown_030[ 0x130 ];
		CUtlVector< void* > m_DepthTextureCache;
	};

	static_assert( offsetof( CClientShadowMgr, m_Shadows ) == 0x2c, "CClientShadowMgr ABI changed" );
	static_assert( offsetof( CClientShadowMgr, m_DepthTextureCache.m_Size ) == 0x16c, "CClientShadowMgr ABI changed" );

}

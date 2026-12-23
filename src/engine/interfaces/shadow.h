#pragma once

#include "interface.h"
#include "material_buckets.h"
#include "tier1.h"

#include <cstddef>
#include <cstdint>

namespace p2sr::sdk {

	// IShadowMgr exposes engine state for an active shadow handle.
	class IShadowMgr final : public Interface {
	public:
		static constexpr std::size_t set_flashlight_depth_texture_slot{ 19 };
		static constexpr std::size_t get_flashlight_state_slot{ 20 };

		// the stock depth selector passes (handle, null, 0) for every light it
		// culls, so a culled light never samples a depth slot reused this frame.
		void SetFlashlightDepthTexture( unsigned short handle, void* texture, unsigned char stencil_bit ) {
			call_virtual< void, unsigned short, void*, unsigned char >( this, set_flashlight_depth_texture_slot, handle,
			                                                            texture, stencil_bit );
		}

		const void* GetFlashlightState( unsigned short handle ) {
			return call_virtual< const void*, unsigned short >( this, get_flashlight_state_slot, handle );
		}

		// client BuildFlashlight tests this before any leaf enumeration and, when
		// set (with a render-context condition), projects the light without
		// receivers. a projection built in either mode is only valid in that mode.
		static constexpr std::size_t leafless_flashlight_mode_slot{ 29 };

		bool LeaflessFlashlightMode( ) {
			return call_virtual< bool >( this, leafless_flashlight_mode_slot );
		}
	};

	// the engine's per-flashlight state, only its world surface buckets. the
	// list holding the states steps its nodes by 0x300 bytes.
	struct alignas( 16 ) FlashlightInfo_t {
		std::uint8_t       m_unknown_000[ 0x240 ];
		material_buckets_t m_MaterialBuckets;
		std::uint8_t       m_unknown_290[ 0x60 ];
	};

	using flashlight_node_t = utl_list_node_t< FlashlightInfo_t >;

	static_assert( offsetof( FlashlightInfo_t, m_MaterialBuckets ) == 0x240, "FlashlightInfo_t ABI changed" );
	static_assert( offsetof( flashlight_node_t, m_next ) == 0x2f2, "FlashlightInfo_t ABI changed" );
	static_assert( sizeof( flashlight_node_t ) == 0x300, "FlashlightInfo_t ABI changed" );

	// the engine's CShadowMgr, the fields its flashlight bucket clear reads.
	struct CShadowMgr {
		std::uint8_t      m_unknown_00000[ 0x14190 ];
		utl_linked_list_t m_FlashlightStates;  // of FlashlightInfo_t
		std::uint8_t      m_unknown_141ac[ 0xc ];
		bool              m_bSinglePassFlashlight;
	};

	static_assert( offsetof( CShadowMgr, m_FlashlightStates ) == 0x14190, "CShadowMgr ABI changed" );
	static_assert( offsetof( CShadowMgr, m_bSinglePassFlashlight ) == 0x141b8, "CShadowMgr ABI changed" );

	// the client's ClientShadow_t, list links included (docs/re/fixes.md).
	struct ClientShadow_t {
		std::uint8_t  m_unknown_00[ 0xa0 ];
		std::uint32_t m_hTargetEntity;
		std::uint8_t  m_unknown_a4[ 0x70 ];

		// BuildFlashlight walks this entity's live child hierarchy instead of
		// the leaf system when it is set; 0xffffffff is the invalid EHANDLE.
		bool has_target_entity( ) const noexcept {
			return m_hTargetEntity != 0xffffffffu;
		}
	};

	static_assert( offsetof( ClientShadow_t, m_hTargetEntity ) == 0xa0, "ClientShadow_t ABI changed" );
	static_assert( sizeof( ClientShadow_t ) == 0x114, "ClientShadow_t ABI changed" );

	// the client's CClientShadowMgr: its shadows by handle, and the depth
	// textures flashlights draw into.
	struct CClientShadowMgr {
		void*                 m_vmt;
		std::uint8_t          m_unknown_004[ 0x28 ];
		ClientShadow_t*       m_Shadows;
		std::uint8_t          m_unknown_030[ 0x130 ];
		utl_vector_t< void* > m_DepthTextureCache;
	};

	static_assert( offsetof( CClientShadowMgr, m_Shadows ) == 0x2c, "CClientShadowMgr ABI changed" );
	static_assert( offsetof( CClientShadowMgr, m_DepthTextureCache.m_Size ) == 0x16c, "CClientShadowMgr ABI changed" );

}

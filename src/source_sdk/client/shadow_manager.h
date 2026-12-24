#pragma once

#include "function.h"
#include "game_modules.h"
#include "global.h"
#include "linux_build.h"
#include "tier1/utl_containers.h"
#include "virtual.h"

#include <cstddef>
#include <cstdint>

namespace p2sr::sdk {

	struct ConVar;
	struct CViewSetup;
	class IClientRenderable;
	class IShadowMgr;

	// the client's pointer to the engine's shadows, where it builds the list of lights that get a depth map
	// (docs/re/fixes.md).
	inline Global< IShadowMgr* > shadowmgr{
	    client, "0F B7 3A 8B 0D [? ? ? ?] 69 FF 14 01 00 00 03 7E 2C",
	    on_linux( "69 C0 14 01 00 00 03 43 2C 89 C1 89 85 ? ? ? ? A1 [? ? ? ?] 0F B7 49 04" ) };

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

	// the handle of no shadow.
	inline constexpr std::uint16_t CLIENTSHADOW_INVALID_HANDLE{ 0xffff };

	// what a shadow falls on.
	enum ShadowReceiver_t : int {
		SHADOW_RECEIVER_BRUSH_MODEL  = 0,
		SHADOW_RECEIVER_STATIC_PROP  = 1,
		SHADOW_RECEIVER_STUDIO_MODEL = 2,
	};

	// the client's CClientShadowMgr: its shadows by handle, and the depth textures flashlights draw into.
	struct CClientShadowMgr {
		union {
			void* m_vmt;

			Virtual< void( std::uint16_t handle ), 17, on_linux( 18 ) > DestroyShadow;

			// projects a light again, without force only when something about it changed.
			Virtual< void( std::uint16_t handle, bool force ), 24, on_linux( 25 ) > UpdateProjectedTexture;
		};

		// picks the lights that get a depth map in a view, the ones for the high resolution first, and returns how
		// many (docs/re/fixes.md).
		static inline Function< int( CClientShadowMgr* manager, const CViewSetup* view, int maximum,
		                             std::uint16_t* handles, int* high_priority_count ) >
		    BuildActiveShadowDepthList{
		        client, "53 8B DC 83 EC 08 83 E4 F0 83 C4 04 55 8B 6B 04 89 6C 24 04 8B EC B8 88 11",
		        on_linux(
		            "55 57 56 53 81 EC 98 11 00 00 8B 84 24 BC 11 00 00 8B 9C 24 B8 11 00 00 C7 00 00 00 00 00" ) };

		// ComputeShadowDepthTextures: its call that picks a view's lights, and its search for a free depth slot, with
		// the offset of the slots' count in the shadow manager.
		static constexpr Signature build_active_call{
		    client, "EC 00 00 00 00 [1: E8 ? ? ? ?] 8B 15",
		    on_linux( "8D 85 ? ? ? ? 50 68 00 04 00 00 57 53 [1: E8 ? ? ? ?] 8B 95 ? ? ? ? 83 C4 20" ) };

		static constexpr Signature depth_slot_search{
		    client, "75 D8 8B 81 [1: ? ? 00 00]",
		    on_linux( "8B 83 [1: ? ? 00 00] 83 C4 10 B9 00 00 00 00 80 BE 94 00 00 00 00 0F 44 8D ? ? ? ? 39 C1 7D ? "
		              "8B 93 ? ? 00 00" ) };

		using RemoveShadowFromDirtyList_t = void( CClientShadowMgr* manager, std::uint16_t handle );

		// what takes a light off the lists of the ones to update, by UpdateProjectedTexture's call of it.
		static Address RemoveShadowFromDirtyList( Address UpdateProjectedTexture ) noexcept {
			return UpdateProjectedTexture.add( os::linux_build ? 0x4e : 0x75 ).call_target( );
		}

		// gives a shadow to what it touches (docs/re/viewmodel.md).
		static inline Function< void( CClientShadowMgr* manager, std::uint16_t handle, IClientRenderable* renderable,
		                              ShadowReceiver_t type ) >
		    AddShadowToReceiver{ client, "55 8B EC 51 53 56 57 | 0F B7 7D",
		                         on_linux( "55 89 E5 57 56 53 | 83 EC 44 8B 45 0C 8B 5D 08 8B 55 14 8B 75 10 89 45 C8 "
		                                   "0F B7 C0 8B 7B 2C 89 45 D4 69 C0 14 01 00 00" ) };

		std::uint8_t        m_unknown_004[ 0x28 ];
		ClientShadow_t*     m_Shadows;
		std::uint8_t        m_unknown_030[ 0x130 ];
		CUtlVector< void* > m_DepthTextureCache;
	};

	static_assert( offsetof( CClientShadowMgr, m_Shadows ) == 0x2c, "CClientShadowMgr ABI changed" );
	static_assert( offsetof( CClientShadowMgr, m_DepthTextureCache.m_Size ) == 0x16c, "CClientShadowMgr ABI changed" );

	// the client's only one, from a call that is given it (docs/re/fixes.md).
	inline Global< CClientShadowMgr > s_ClientShadowMgr{
	    client, "50 57 53 B9 [? ? ? ?] E8",
	    on_linux( "89 F8 0F B6 F8 89 F0 0F B6 F0 57 56 68 [? ? ? ?] E8 ? ? ? ? 83 C4 10 5B 5E" ) };

	// what the client's r_flashlightmodels reads its value from, by UpdateProjectedTexture's read of it.
	inline Global< ConVar* > r_flashlightmodels_parent{
	    client, "[? ? ? ?] 83 79 30 00 8D 86",
	    on_linux( "A1 [? ? ? ?] 8B 0D ? ? ? ? 8B 40 30 89 85 ? ? ? ? 8B 83 A0 00 00 00 83 F8 FF" ) };

}

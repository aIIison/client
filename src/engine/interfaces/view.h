#pragma once

#include "game_modules.h"
#include "math_types.h"
#include "method_table.h"
#include "virtual.h"

#include <cstddef>
#include <cstdint>

namespace p2sr::sdk {

	// CViewSetup, one view to render (the public SDK's view_shared.h; docs/re/fixes.md). plain data, so the
	// same on both compilers.
	struct CViewSetup {
		int          x;
		int          m_nUnscaledX;
		int          y;
		int          m_nUnscaledY;
		int          width;
		int          m_nUnscaledWidth;
		int          height;
		int          m_nUnscaledHeight;
		bool         m_bOrtho;
		float        m_OrthoLeft;
		float        m_OrthoTop;
		float        m_OrthoRight;
		float        m_OrthoBottom;
		bool         m_bViewToProjectionOverride;
		std::uint8_t m_unknown_38[ 0x30 ];
		float        fov;
		float        fovViewmodel;
		vec3_t       origin;
		vec3_t       angles;
		float        zNear;
		float        zFar;
		float        zNearViewmodel;
		float        zFarViewmodel;
		float        m_flAspectRatio;
		std::uint8_t m_projection_rest[ 0x20 ];  // the rest of what a light's projection sets
		std::uint8_t m_unknown_bc[ 0x44 ];
		std::uint8_t m_draw_flags;  // the first byte of the view's packed bools
		std::uint8_t m_unknown_101[ 3 ];
	};

	static_assert( offsetof( CViewSetup, m_nUnscaledX ) == 0x04, "CViewSetup ABI changed" );
	static_assert( offsetof( CViewSetup, m_nUnscaledY ) == 0x0c, "CViewSetup ABI changed" );
	static_assert( offsetof( CViewSetup, width ) == 0x10, "CViewSetup ABI changed" );
	static_assert( offsetof( CViewSetup, m_nUnscaledWidth ) == 0x14, "CViewSetup ABI changed" );
	static_assert( offsetof( CViewSetup, height ) == 0x18, "CViewSetup ABI changed" );
	static_assert( offsetof( CViewSetup, m_nUnscaledHeight ) == 0x1c, "CViewSetup ABI changed" );
	static_assert( offsetof( CViewSetup, m_bOrtho ) == 0x20, "CViewSetup ABI changed" );
	static_assert( offsetof( CViewSetup, m_OrthoLeft ) == 0x24, "CViewSetup ABI changed" );
	static_assert( offsetof( CViewSetup, m_bViewToProjectionOverride ) == 0x34, "CViewSetup ABI changed" );
	static_assert( offsetof( CViewSetup, fov ) == 0x68, "CViewSetup ABI changed" );
	static_assert( offsetof( CViewSetup, origin ) == 0x70, "CViewSetup ABI changed" );
	static_assert( offsetof( CViewSetup, angles ) == 0x7c, "CViewSetup ABI changed" );
	static_assert( offsetof( CViewSetup, zNear ) == 0x88, "CViewSetup ABI changed" );
	static_assert( offsetof( CViewSetup, zFar ) == 0x8c, "CViewSetup ABI changed" );
	static_assert( offsetof( CViewSetup, m_flAspectRatio ) == 0x98, "CViewSetup ABI changed" );
	static_assert( offsetof( CViewSetup, m_unknown_bc ) == 0xbc, "CViewSetup ABI changed" );
	static_assert( offsetof( CViewSetup, m_draw_flags ) == 0x100, "CViewSetup ABI changed" );
	static_assert( sizeof( CViewSetup ) == 0x104, "CViewSetup ABI changed" );

	// the client's CViewRender: one view per split-screen slot.
	struct CViewRender {
		union {
			void* m_vmt;

			// draws one slot's view.
			Virtual< void( const CViewSetup* view, const void* hud_view, int clear_flags, int what_to_draw ), 6 >
			    RenderView;

			// draws the depth map of one light into a texture. false when it didn't.
			Virtual< bool( void* color, void* depth, const CViewSetup* view ), 29 > UpdateShadowDepthTexture;
		};

		CViewSetup m_UserView[ 2 ];

		// RenderView's call of DrawViewModels( view, draw ), right after the world and its entities and before the
		// post-processing (docs/re/world_overlay.md).
		static constexpr Signature draw_view_models_call{
		    client,
		    "8B 82 90 00 00 00 8B CE FF D0 53 8B CE E8 ? ? ? ? 8A 4D 14 80 E1 01 0F B6 D1 52 53 8B CE [1: E8 ? ? ? ?] "
		    "8B CE E8 ? ? ? ? E8",
		    on_linux(
		        "8B 45 08 83 C4 10 8B 00 8B 80 94 00 00 00 3D ? ? ? ? 0F 85 ? ? ? ? E8 ? ? ? ? 83 EC 0C 50 E8 ? ? "
		        "? ? 83 C4 10 83 EC 08 53 FF 75 08 E8 ? ? ? ? 8B 45 18 83 C4 0C 83 E0 01 50 53 FF 75 08 [1: E8 ? "
		        "? ? ?] 59 FF 75 08 E8" ) };

		// its table, by its Render, which is in slot 5 (docs/re/fixes.md).
		static inline MethodTable< CViewRender > table{
		    client,
		    "55 8B EC 81 EC 70 01 00 00 53 56 57 8B F9 8B 0D ? ? ? ? 89 7D F4 FF 15 ? ? ? ? 33 F6 88 45 FB 84 C0 74 1A "
		    "8B 0D ? ? ? ? 6A 04 56 68 ? ? ? ? 56 68",
		    on_linux( "55 89 E5 57 56 53 81 EC 9C 01 00 00 A1 ? ? ? ? 89 85 5C FE FF FF 85 C0 0F 85 ? ? ? ? C7 85 9C "
		              "FE FF FF 00 00 00 00 8B 45 08" ),
		    5 };
	};

	static_assert( offsetof( CViewRender, m_UserView ) == 0x04, "CViewRender ABI changed" );

}

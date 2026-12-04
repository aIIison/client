#pragma once

#include "math_types.h"

#include <cstddef>
#include <cstdint>

namespace p2sr::sdk {

	// CViewSetup, one view to render (the public SDK's view_shared.h;
	// docs/re/fixes.md). plain data, so the same on both compilers.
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
		void*      m_vmt;
		CViewSetup m_UserView[ 2 ];
	};

	static_assert( offsetof( CViewRender, m_UserView ) == 0x04, "CViewRender ABI changed" );

	// the loaded map's worldbrushdata_t; only its count of func_occluders.
	struct worldbrushdata_t {
		std::uint8_t m_unknown_00[ 0x28 ];
		int          numoccluders;
	};

	static_assert( offsetof( worldbrushdata_t, numoccluders ) == 0x28, "worldbrushdata_t ABI changed" );

}

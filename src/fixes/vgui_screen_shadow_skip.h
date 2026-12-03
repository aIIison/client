#pragma once

#include "abi.h"
#include "hook.h"
#include "portal2_context.h"

#include <atomic>
#include <cstdint>

namespace p2sr {

	// in-world VGUI screens (C_VGuiScreen) are opaque renderables, so every
	// flashlight shadow-depth pass draws them: DrawModel lays out and paints the
	// whole panel tree, text and all, through vguimatsurface into a depth-only
	// target. In the split-screen co-op lobby that was 3.2% of the main thread.
	// Skipping them only in VIEW_SHADOW_DEPTH_TEXTURE views means a screen panel
	// no longer occludes a projected light; the panels sit flush on walls.
	// verifiers accept that for the co-op hub, where it was measured, but not
	// for every map, so it acts only there (#580).
	bool vgui_shadow_skip_map( const char* map ) noexcept;

	class VguiScreenShadowSkip {
	public:
		~VguiScreenShadowSkip( );

		bool install( const portal2_modules_t& modules );
		void remove( );

		void set_enabled( bool enabled ) noexcept {
			m_enabled.store( enabled, std::memory_order_relaxed );
		}

		bool enabled( ) const noexcept {
			return m_enabled.load( std::memory_order_relaxed );
		}

		// the map that is loading or loaded; the skip acts only on the maps
		// vgui_shadow_skip_map allows.
		void set_map( const char* map ) noexcept {
			m_map_allowed.store( vgui_shadow_skip_map( map ), std::memory_order_relaxed );
		}

		bool map_allowed( ) const noexcept {
			return m_map_allowed.load( std::memory_order_relaxed );
		}

		bool installed( ) const noexcept {
			return m_draw_model.installed( );
		}

		std::uint64_t skipped_count( ) const noexcept {
			return m_skipped.load( std::memory_order_relaxed );
		}

		// the hooked C_VGuiScreen::DrawModel slot, for a feature chained after it.
		void** draw_model_slot( ) const noexcept {
			return m_draw_model_slot;
		}

	private:
		using draw_model_fn_t = int( P2SR_THISCALL* )( void*, int, const void* );

		static int P2SR_THISCALL_HOOK DrawModel( void* self P2SR_EDX, int flags, const void* instance );

		static VguiScreenShadowSkip* m_instance;

		VmtHook                      m_draw_model;
		void**                       m_draw_model_slot{ };
		const int*                   m_current_view_id{ };
		std::atomic_bool             m_enabled{ };
		std::atomic_bool             m_map_allowed{ };
		std::atomic< std::uint64_t > m_skipped{ };
	};

}

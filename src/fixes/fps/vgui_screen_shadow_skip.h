#pragma once

#include "abi.h"
#include "hook.h"
#include "portal2_context.h"

#include <atomic>
#include <cstdint>

namespace p2sr {

	// whether the skip acts on this map: only the co-op hub, both versions. verifiers accept it there, where it was
	// measured (docs/performance.md) and the wall screens sit flush on the walls, but not for every map.
	bool vgui_shadow_skip_map( const char* map ) noexcept;

	// vgui_shadow_skip: leaves the in-world screens (C_VGuiScreen) out of the flashlights' shadow-depth passes.
	//
	// they are opaque renderables, so every pass laid out and painted the whole panel tree, text and all, into a
	// depth-only target. skipped, a screen no longer blocks a projected light.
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

		// the map that is loading or loaded.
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

	private:
		using draw_model_fn_t = int( P2SR_THISCALL* )( void*, int, const void* );

		static int P2SR_THISCALL_HOOK DrawModel( void* self P2SR_EDX, int flags, const void* instance );

		static VguiScreenShadowSkip* m_instance;

		VmtHook m_draw_model;

		// the client's g_CurrentViewID.
		const int* m_current_view_id{ };

		std::atomic_bool             m_enabled{ };
		std::atomic_bool             m_map_allowed{ };
		std::atomic< std::uint64_t > m_skipped{ };
	};

}

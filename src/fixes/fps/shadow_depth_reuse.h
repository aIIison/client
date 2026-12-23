#pragma once

#include "abi.h"
#include "display_hooks.h"
#include "hook.h"
#include "interfaces/server.h"
#include "interfaces/view.h"
#include "math_types.h"
#include "portal2_context.h"
#include "qpc.h"

#include <array>
#include <atomic>
#include <cstdint>

namespace p2sr {

	// shadow_depth_reuse: draws a flashlight's shadow-depth map once a frame, not once per split-screen view
	// (docs/performance.md).
	//
	// a map is drawn from the light, not the camera, so rendering the same light into the same texture again changes
	// nothing. with the stable depth order (ProjectedShadowCache) every view gives a light the same slot.
	class ShadowDepthReuse {
	public:
		~ShadowDepthReuse( );

		bool install( const portal2_modules_t& modules, const Portal2Interfaces& interfaces );
		void remove( );

		// main thread: the view whose depth maps render next (its CViewSetup in CViewRender, one per split-screen slot;
		// its origin is the eye).
		void begin_view( const sdk::CViewSetup* view ) noexcept;

		void set_enabled( bool enabled ) noexcept {
			m_enabled.store( enabled, std::memory_order_relaxed );
		}

		bool enabled( ) const noexcept {
			return m_enabled.load( std::memory_order_relaxed );
		}

		bool installed( ) const noexcept {
			return m_update_depth.installed( );
		}

		std::uint64_t rendered_count( ) const noexcept {
			return m_rendered.load( std::memory_order_relaxed );
		}

		std::uint64_t reused_count( ) const noexcept {
			return m_reused.load( std::memory_order_relaxed );
		}

		// also reuses a light's map across frames, refreshing it at most this many times per second (0: same frame
		// only). a light whose view changes re-renders at once; a moving caster's shadow lags by under 1/fps s.
		void set_max_fps( int fps ) noexcept {
			m_max_fps.store( fps < 0 ? 0 : fps, std::memory_order_relaxed );
		}

		// forgets every recorded map: level loads and device restores can leave a depth texture's contents undefined.
		void invalidate( ) noexcept {
			m_invalidate.store( true, std::memory_order_release );
		}

		// an invalidate( ) the next depth render hasn't seen yet.
		bool invalidated( ) const noexcept {
			return m_invalidate.load( std::memory_order_acquire );
		}

		// invalidates on every device Reset too. detach_display( ) and remove( ) take it back.
		void attach_display( DisplayHooks& display ) noexcept;
		void detach_display( ) noexcept;

		// the view-setup fields ComputeShadowDepthTextures writes for a light, one after the other.
		static constexpr std::size_t key_size{ 0x80 };
		using key_t = std::array< std::uint8_t, key_size >;
		static key_t make_key( const sdk::CViewSetup& view ) noexcept;

	private:
		// what one depth texture holds: which light, from when, and for which player's view.
		struct entry_t {
			const void* m_texture{ };
			int         m_frame{ -1 };  // -1: its render failed
			Qpc::tick_t m_time{ };
			key_t       m_key{ };
			const void* m_viewer{ };
			vec3_t      m_viewer_eye{ };
		};

		// whether the entry's map is recent enough to stand in for one drawn now.
		bool fresh( const entry_t& entry, int frame, Qpc::tick_t now ) const noexcept;

		// whether the entry's map looks the same from the view that renders now.
		bool shareable( const sdk::CViewSetup& light, const entry_t& entry ) const noexcept;
		void repeat_draw_state( ) const noexcept;

		using update_depth_fn_t = bool( P2SR_THISCALL* )( void*, void*, void*, const sdk::CViewSetup* );

		static bool P2SR_THISCALL_HOOK UpdateShadowDepthTexture( void* self P2SR_EDX, void* color, void* depth,
		                                                         const sdk::CViewSetup* view );

		static ShadowDepthReuse* m_instance;

		VmtHook                      m_update_depth;
		sdk::CGlobalVarsBase* const* m_globals{ };
		sdk::IMaterialSystem*        m_materials{ };
		DisplayHooks*                m_display{ };

		// the view whose depth maps render now, and its eye.
		const void* m_viewer{ };
		vec3_t      m_viewer_eye{ };

		// the maps seen last, one per depth texture.
		std::array< entry_t, 32 > m_entries{ };

		std::atomic_bool             m_enabled{ };
		std::atomic_bool             m_invalidate{ };
		std::atomic_int              m_max_fps{ };
		std::atomic< std::uint64_t > m_rendered{ };
		std::atomic< std::uint64_t > m_reused{ };
	};

}

#pragma once

#include "client/view.h"
#include "display_hooks.h"
#include "events.h"
#include "feature.h"
#include "math_types.h"
#include "refresh_pace.h"
#include "server/global_vars.h"
#include "typed_hook.h"

#include <array>
#include <atomic>
#include <cstdint>
#include <string>

namespace p2sr {
	namespace sdk {
		class IMaterialSystem;
	}

	// shadow_depth_reuse: draws a flashlight's shadow-depth map once a frame, not once per split-screen view
	// (docs/performance.md). it is drawn from the light, not the camera, so a second time changes nothing. with the
	// stable depth order (ProjectedShadowCache) every view gives a light the same slot.
	class ShadowDepthReuse : public Feature< ShadowDepthReuse > {
	public:
		ShadowDepthReuse( );

		void install( ) override;
		void remove( ) override;
		void set_enabled( bool on ) override;

		std::string detail( ) const override;

		void on_frame( const frame_event_t& event );

		// a new map has new textures, whether it reuses them now or not.
		void on_map_loaded( const map_loaded_event_t& event );

		// main thread: the view whose depth maps render next (its CViewSetup in CViewRender, one per split-screen slot;
		// its origin is the eye).
		void begin_view( const sdk::CViewSetup* view ) noexcept;

		// also reuses a light's map across frames, refreshing it about this many times per second (0: same frame only).
		// a light whose view changes re-renders at once; a moving caster's shadow lags by under 1/fps s.
		void set_max_fps( int fps ) noexcept {
			m_max_fps.store( fps < 0 ? 0 : fps, std::memory_order_relaxed );
		}

		// the display adjustments, null for none: after a device Reset no depth texture holds what was drawn into it.
		void attach_display( DisplayHooks* display );

		// forgets every recorded map: level loads and device restores can leave a depth texture's contents undefined.
		void invalidate( ) noexcept {
			m_invalidate.store( true, std::memory_order_release );
		}

		// an invalidate( ) the next depth render hasn't seen yet.
		bool invalidated( ) const noexcept {
			return m_invalidate.load( std::memory_order_acquire );
		}

		// the view-setup fields ComputeShadowDepthTextures writes for a light, one after the other.
		static constexpr std::size_t key_size{ 0x80 };
		using key_t = std::array< std::uint8_t, key_size >;
		static key_t make_key( const sdk::CViewSetup& view ) noexcept;

	private:
		bool hears( ) const noexcept override {
			return true;
		}

		// what one depth texture holds: which light, from when, and for which player's view.
		struct entry_t {
			const void* m_texture{ };
			int         m_frame{ -1 };  // -1: its render failed
			Qpc::tick_t m_time{ };      // the start of that frame
			key_t       m_key{ };
			const void* m_viewer{ };
			vec3_t      m_viewer_eye{ };
		};

		// whether the entry's map is recent enough to stand in for one drawn now.
		bool fresh( const entry_t& entry, int frame ) const noexcept;

		// whether the entry's map looks the same from the view that renders now.
		bool shareable( const sdk::CViewSetup& light, const entry_t& entry ) const noexcept;
		void repeat_draw_state( ) const noexcept;

		static bool UpdateShadowDepthTexture( sdk::CViewRender* render, void* color, void* depth,
		                                      const sdk::CViewSetup* view );

		static ShadowDepthReuse* m_instance;

		static inline Hook< bool( sdk::CViewRender*, void*, void*, const sdk::CViewSetup* ) > m_UpdateShadowDepthTexture;

		// gpGlobals: a map is only reused within one frame.
		sdk::CGlobalVarsBase* const* m_globals{ };
		sdk::IMaterialSystem*        m_materials{ };
		DisplayHooks*                m_display{ };

		// the view whose depth maps render now, and its eye.
		const void* m_viewer{ };
		vec3_t      m_viewer_eye{ };

		// which frames refresh them.
		RefreshPace m_pace;

		// the maps seen last, one per depth texture.
		std::array< entry_t, 32 > m_entries{ };

		std::atomic_bool             m_invalidate{ };
		std::atomic_int              m_max_fps{ };
		std::atomic< std::uint64_t > m_rendered{ };
		std::atomic< std::uint64_t > m_reused{ };
	};

	// shadow_depth_fps: how often a map reused across frames is drawn anew.
	class ShadowDepthRate : public Feature< ShadowDepthRate > {
	public:
		ShadowDepthRate( );

		void follow( ) override;

		std::string detail( ) const override;
	};

}

#pragma once

#include "client/vgui_screen.h"
#include "events.h"
#include "feature.h"
#include "typed_hook.h"

#include <atomic>
#include <cstdint>
#include <string>

namespace p2sr {

	// whether the skip acts on this map: only the co-op hub, both versions. verifiers accept it there, where it was
	// measured (docs/performance.md) and the wall screens sit flush on the walls, but not for every map.
	bool vgui_shadow_skip_map( const char* map ) noexcept;

	// vgui_shadow_skip: leaves the in-world screens (C_VGuiScreen) out of the flashlights' shadow-depth passes, each of
	// which painted the whole panel tree, text and all, into a depth-only target. skipped, a screen no longer blocks a
	// projected light.
	class VguiScreenShadowSkip : public Feature< VguiScreenShadowSkip > {
	public:
		VguiScreenShadowSkip( );
		~VguiScreenShadowSkip( ) override;

		void install( ) override;
		void remove( ) override;

		void on_map_loaded( const map_loaded_event_t& event );

		std::string detail( ) const override;

	private:
		static int DrawModel( sdk::IClientRenderable* renderable, int flags, const void* instance );

		// off too: switching it on acts on the map that is there.
		bool hears( ) const noexcept override {
			return true;
		}

		bool map_allowed( ) const noexcept {
			return m_map_allowed.load( std::memory_order_relaxed );
		}

		static VguiScreenShadowSkip* m_instance;

		static inline Hook< int( sdk::IClientRenderable*, int, const void* ) > m_DrawModel;

		// the client's g_CurrentViewID.
		const int* m_current_view_id{ };

		std::atomic_bool             m_map_allowed{ };
		std::atomic< std::uint64_t > m_skipped{ };  // draws
	};

}

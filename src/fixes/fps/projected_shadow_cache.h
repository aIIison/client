#pragma once

#include "client/client_dll.h"
#include "client/renderable.h"
#include "client/shadow_manager.h"
#include "client/view.h"
#include "console_commands.h"
#include "engine/models.h"
#include "engine/shadow_manager.h"
#include "portal2_context.h"
#include "typed_hook.h"

#include <atomic>
#include <cstdint>
#include <mutex>
#include <vector>

namespace p2sr {

	class FrameMetrics;

	// shadow_cache: skips rebuilding a projected light whose shadow entry is byte for byte what it was. one projected
	// through the client leaf system stays cached until the light, map or device changes; one bound to a target entity
	// reads its live children, so it is reused only within one client update (a generation).
	class ProjectedShadowCache {
	public:
		~ProjectedShadowCache( );

		bool install( const portal2_modules_t& modules, const Portal2Interfaces& interfaces, FrameMetrics* metrics );
		void remove( );

		// ends the current generation. lights projected through the leaf system survive it.
		void invalidate( ) noexcept;

		// drops every cached light: map, device and model-transfer changes, and the row switched on or off.
		void invalidate_all( ) noexcept;

		void set_enabled( bool enabled ) noexcept;

		bool enabled( ) const noexcept {
			return m_enabled.load( std::memory_order_relaxed );
		}

		// hands the selected lights to ComputeShadowDepthTextures in handle order, when that can't change which lights
		// receive depth slots.
		void set_stable_depth_order( bool enabled ) noexcept {
			m_stable_depth_order.store( enabled, std::memory_order_relaxed );
		}

		// told the main view (one per split-screen slot) at the start of each ComputeShadowDepthTextures, before any of
		// its depth maps render.
		using view_listener_fn_t = void ( * )( void* context, const sdk::CViewSetup* view );
		void set_view_listener( view_listener_fn_t listener, void* context ) noexcept {
			m_view_context = context;
			m_view_listener.store( listener, std::memory_order_release );
		}

		bool installed( ) const noexcept {
			const bool projection = m_UpdateProjectedTexture.installed( ) && m_BuildActiveShadowDepthList.installed( );
			const bool lifetime   = m_ChangeInstance.installed( ) && m_DestroyShadow.installed( );

			return projection && lifetime && m_FrameStageNotify.installed( );
		}

		unsigned int hit_count( ) const noexcept {
			return m_hits.load( std::memory_order_relaxed );
		}

	private:
		// one light's last rebuild: what it was built from, and when.
		struct cached_state_t {
			std::uint16_t       m_handle{ };
			sdk::ClientShadow_t m_entry{ };
			int                 m_flashlight_models_value{ };
			std::uint64_t       m_generation{ };
			bool                m_persistent{ };  // projected through the leaf system, so it outlives its generation
		};

		using state_iterator_t = std::vector< cached_state_t >::iterator;

		static void UpdateProjectedTexture( sdk::CClientShadowMgr* manager, std::uint16_t handle, bool force );
		static void DestroyShadow( sdk::CClientShadowMgr* manager, std::uint16_t handle );
		static int  BuildActiveShadowDepthList( sdk::CClientShadowMgr* manager, const sdk::CViewSetup* view, int maximum,
		                                        std::uint16_t* handles, int* high_priority_count );
		static void FrameStageNotify( sdk::IBaseClientDLL* client, int stage );
		static bool ChangeInstance( sdk::IVModelRender* render, std::uint16_t handle,
		                            sdk::IClientRenderable* renderable );

		// the engine and client globals a cached projection depends on.
		bool find_globals( );

		// drops one light that goes away.
		void forget( std::uint16_t handle ) noexcept;

		// a light's state, with m_state_mutex held: the one there is, that or a new one, and whether the projection it
		// describes is still right.
		state_iterator_t find_state( std::uint16_t handle ) noexcept;
		cached_state_t&  find_or_add_state( std::uint16_t handle );
		bool             reusable( std::uint16_t handle, const sdk::ClientShadow_t& entry, int models_value ) noexcept;

		static ProjectedShadowCache* m_instance;

		static inline Hook< void( sdk::CClientShadowMgr*, std::uint16_t, bool ) >                              m_UpdateProjectedTexture;
		static inline Hook< void( sdk::CClientShadowMgr*, std::uint16_t ) >                                    m_DestroyShadow;
		static inline Hook< int( sdk::CClientShadowMgr*, const sdk::CViewSetup*, int, std::uint16_t*, int* ) > m_BuildActiveShadowDepthList;
		static inline Hook< void( sdk::IBaseClientDLL*, int ) >                                                m_FrameStageNotify;
		static inline Hook< bool( sdk::IVModelRender*, std::uint16_t, sdk::IClientRenderable* ) >              m_ChangeInstance;

		FrameMetrics* m_metrics{ };

		// the cached lights. a generation is one client update; an epoch lasts until every light is dropped or one is
		// destroyed.
		std::vector< cached_state_t > m_states;
		std::mutex                    m_state_mutex;
		std::uint64_t                 m_generation{ };
		std::uint64_t                 m_epoch{ };

		// what the hooks read and call in the game.
		sdk::ConVar* const*     m_flashlight_models_parent{ };
		sdk::IShadowMgr* const* m_shadow_manager{ };
		bool                    m_depth_capacity_known{ };

		function_pointer_t< sdk::CClientShadowMgr::RemoveShadowFromDirtyList_t > m_remove_dirty{ };

		std::atomic< view_listener_fn_t > m_view_listener{ };
		void*                             m_view_context{ };

		std::atomic_bool m_enabled{ };
		std::atomic_bool m_stable_depth_order{ };
		std::atomic_uint m_hits{ };
	};

}

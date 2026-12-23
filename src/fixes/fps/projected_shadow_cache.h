#pragma once

#include "abi.h"
#include "fixes_signatures.h"
#include "console_commands.h"
#include "hook.h"
#include "interfaces/shadow.h"
#include "interfaces/view.h"
#include "portal2_context.h"
#include "sdk.h"

#include <array>
#include <atomic>
#include <cstdint>
#include <mutex>
#include <vector>

namespace p2sr {

	namespace game {
		struct fixes_signatures_t;
	}

	class FrameMetrics;

	// reuse a byte-identical projected-light rebuild. lights projected through
	// the client leaf system stay cached until the light, map, or device changes:
	// the leaf system itself moves receivers between lit leaves. lights bound
	// to a target entity read its live child hierarchy, so their reuse stays
	// limited to one client-update generation. Dirty-list cleanup still runs on
	// every cache hit.
	class ProjectedShadowCache {
	public:
		~ProjectedShadowCache( );

		bool install( const portal2_modules_t& modules, const Portal2Interfaces& interfaces, FrameMetrics* metrics );
		void remove( );

		// end the current client-update generation. only target-entity lights
		// depend on per-update entity state, so leaf-projected lights survive.
		void invalidate( ) noexcept;

		// drop every cached light: map, device, model-transfer, and A/B changes.
		void invalidate_all( ) noexcept;

		void set_enabled( bool enabled ) noexcept;

		bool enabled( ) const noexcept {
			return m_enabled.load( std::memory_order_relaxed );
		}

		// hand selected lights to ComputeShadowDepthTextures in handle order
		// when that cannot change which lights receive depth slots.
		void set_stable_depth_order( bool enabled ) noexcept {
			m_stable_depth_order.store( enabled, std::memory_order_relaxed );
		}

		// told the main view (one per split-screen slot) at the start of each
		// ComputeShadowDepthTextures, before any of its depth maps render.
		using view_listener_fn_t = void ( * )( void* context, const sdk::CViewSetup* view );
		void set_view_listener( view_listener_fn_t listener, void* context ) noexcept {
			m_view_context = context;
			m_view_listener.store( listener, std::memory_order_release );
		}

		bool installed( ) const noexcept {
			return m_update_projected.installed( ) && m_build_active_depth.installed( ) && m_frame_stage.installed( ) &&
			       m_change_instance.installed( ) && m_destroy_shadow.installed( );
		}

		unsigned int hit_count( ) const noexcept {
			return m_hits.load( std::memory_order_relaxed );
		}

	private:
		struct cached_state_t {
			std::uint16_t       m_handle{ };
			sdk::ClientShadow_t m_entry{ };
			int                 m_flashlight_models_value{ };
			std::uint64_t       m_generation{ };
			bool                m_persistent{ };
		};

		using state_iterator_t = std::vector< cached_state_t >::iterator;

		using update_projected_fn_t   = void( P2SR_THISCALL* )( sdk::CClientShadowMgr*, unsigned int, bool );
		using remove_dirty_fn_t       = void( P2SR_THISCALL* )( void*, unsigned int );
		using build_active_depth_fn_t = int( P2SR_THISCALL* )( sdk::CClientShadowMgr*, const sdk::CViewSetup*, int,
		                                                       std::uint16_t*, int* );
		using frame_stage_fn_t        = void( P2SR_THISCALL* )( void*, int );
		using change_instance_fn_t    = bool( P2SR_THISCALL* )( void*, unsigned short, void* );
		using destroy_shadow_fn_t     = void( P2SR_THISCALL* )( void*, unsigned int );

		static void P2SR_THISCALL_HOOK UpdateProjected( sdk::CClientShadowMgr* self P2SR_EDX, unsigned int handle,
		                                                bool force );
		static void P2SR_THISCALL_HOOK DestroyShadow( void* self P2SR_EDX, unsigned int handle );
		static int P2SR_THISCALL_HOOK  BuildActiveDepthList( sdk::CClientShadowMgr* self P2SR_EDX,
		                                                     const sdk::CViewSetup* view, int maximum,
		                                                     std::uint16_t* output, int* high_priority_count );
		static void P2SR_THISCALL_HOOK FrameStageNotify( void* self P2SR_EDX, int stage );
		static bool P2SR_THISCALL_HOOK ChangeInstance( void* self P2SR_EDX, unsigned short handle, void* renderable );
		bool                           read_globals( const Module& client, const game::fixes_signatures_t& game );
		state_iterator_t               find_state( std::uint16_t handle ) noexcept;

		// whether the projection cached for this shadow is still its result; under m_state_mutex.
		bool reusable( std::uint16_t index, const sdk::ClientShadow_t& entry, int models_value ) noexcept;

		static ProjectedShadowCache* m_instance;

		VmtHook                           m_update_projected;
		CallSitePatch                     m_build_active_depth;
		VmtHook                           m_frame_stage;
		VmtHook                           m_change_instance;
		VmtHook                           m_destroy_shadow;
		FrameMetrics*                     m_metrics{ };
		std::vector< cached_state_t >     m_states;
		std::mutex                        m_state_mutex;
		std::uint64_t                     m_generation{ };
		std::uint64_t                     m_epoch{ };
		ConVar* const*                    m_flashlight_models_cvar_parent{ };
		remove_dirty_fn_t                 m_remove_dirty{ };
		build_active_depth_fn_t           m_original_build_active_depth{ };
		sdk::IShadowMgr**                 m_shadow_manager_parent{ };
		std::atomic_bool                  m_enabled{ };
		std::atomic_bool                  m_stable_depth_order{ };
		std::atomic< view_listener_fn_t > m_view_listener{ };
		void*                             m_view_context{ };
		bool                              m_depth_capacity_known{ };
		std::atomic_uint                  m_hits{ };
	};

}

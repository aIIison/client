#pragma once

#include "abi.h"
#include "hook.h"
#include "interfaces/view.h"
#include "portal2_context.h"

#include <atomic>
#include <cstddef>
#include <cstdint>

namespace p2sr {

	// whether ExtractOccludedRenderables can return its input unchanged. the engine's occlusion system builds its
	// edge list only from the world's func_occluder polygons, so with none every IsOccluded query is false.
	bool occlusion_pass_redundant( const sdk::worldbrushdata_t* world_brush ) noexcept;

	// occlusion_skip: skips the occlusion pass on maps without occluders, which is every map Portal 2 ships.
	//
	// CClientLeafSystem::BuildRenderablesList runs ExtractOccludedRenderables for every view, asking the engine
	// about each studio model and static prop through a mutex-guarded IsOccluded call.
	class OcclusionSkip {
	public:
		~OcclusionSkip( );

		bool install( const portal2_modules_t& modules );
		void remove( );

		void set_enabled( bool enabled ) noexcept {
			m_enabled.store( enabled, std::memory_order_relaxed );
		}

		bool enabled( ) const noexcept {
			return m_enabled.load( std::memory_order_relaxed );
		}

		bool installed( ) const noexcept {
			return m_call.installed( );
		}

		std::uint64_t skipped_count( ) const noexcept {
			return m_skipped.load( std::memory_order_relaxed );
		}

	private:
		using extract_fn_t = int( P2SR_THISCALL* )( void* leaf_system, int count, void* renderables, void* infos );

		static int P2SR_THISCALL_HOOK ExtractOccluded( void* leaf_system P2SR_EDX, int count, void* renderables,
		                                               void* infos );

		static OcclusionSkip* m_instance;

		CallSitePatch m_call;
		extract_fn_t  m_original{ };

		// the engine's host_state.worldbrush: the loaded map, or null.
		sdk::worldbrushdata_t* const* m_world_brush{ };

		std::atomic_bool             m_enabled{ };
		std::atomic< std::uint64_t > m_skipped{ };
	};

}

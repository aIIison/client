#pragma once

#include "client/leaf_system.h"
#include "engine/world_brush.h"
#include "typed_hook.h"

#include <atomic>
#include <cstddef>
#include <cstdint>

namespace p2sr {

	// the only call of ExtractOccludedRenderables, inside BuildRenderablesList: [1: ].
	inline constexpr Signature extract_occluded_call{
	    sdk::client, "8B 55 FC 52 56 50 8B CF [1: E8 ? ? ? ?] 8B 8D ? ? ? ? 8B 95",
	    on_linux( "8B BD ? ? ? ? 57 56 50 53 [1: E8 ? ? ? ?] 83 C4 0C FF B5 ? ? ? ? FF 75 ? 57 56 50" ) };

	// whether ExtractOccludedRenderables can return its input unchanged. the engine's occlusion system builds its
	// edge list only from the world's func_occluder polygons, so with none every IsOccluded query is false.
	bool occlusion_pass_redundant( const sdk::worldbrushdata_t* world_brush ) noexcept;

	// occlusion_skip: skips the occlusion pass on maps without occluders, which is every map Portal 2 ships.
	// BuildRenderablesList asks the engine about each studio model and static prop in every view, through a
	// mutex-guarded IsOccluded call.
	class OcclusionSkip {
	public:
		~OcclusionSkip( );

		bool install( );
		void remove( );

		void set_enabled( bool enabled ) noexcept {
			m_enabled.store( enabled, std::memory_order_relaxed );
		}

		bool enabled( ) const noexcept {
			return m_enabled.load( std::memory_order_relaxed );
		}

		bool installed( ) const noexcept {
			return m_ExtractOccludedRenderables.installed( );
		}

		std::uint64_t skipped_count( ) const noexcept {
			return m_skipped.load( std::memory_order_relaxed );
		}

	private:
		static int ExtractOccludedRenderables( sdk::CClientLeafSystem* leaf_system, int count, void* renderables,
		                                       void* infos );

		static OcclusionSkip* m_instance;

		static inline Hook< int( sdk::CClientLeafSystem*, int, void*, void* ) > m_ExtractOccludedRenderables;

		// the loaded map, or null.
		sdk::worldbrushdata_t* const* m_world_brush{ };

		std::atomic_bool             m_enabled{ };
		std::atomic< std::uint64_t > m_skipped{ };
	};

}

#pragma once

#include "client/leaf_system.h"
#include "engine/world_brush.h"
#include "feature.h"
#include "typed_hook.h"

#include <atomic>
#include <cstdint>
#include <string>

namespace p2sr {

	// whether ExtractOccludedRenderables can return its input unchanged. the engine's occlusion system builds its
	// edge list only from the world's func_occluder polygons, so with none every IsOccluded query is false.
	bool occlusion_pass_redundant( const sdk::worldbrushdata_t* world_brush ) noexcept;

	// occlusion_skip: skips the occlusion pass on maps without occluders, which is every map Portal 2 ships.
	// BuildRenderablesList asks the engine about each studio model and static prop in every view, through a
	// mutex-guarded IsOccluded call.
	class OcclusionSkip : public Feature< OcclusionSkip > {
	public:
		OcclusionSkip( );
		~OcclusionSkip( ) override;

		void install( ) override;
		void remove( ) override;

		std::string detail( ) const override;
		void        report( Report& report ) const override;

	private:
		static int ExtractOccludedRenderables( sdk::CClientLeafSystem* leaf_system, int count, void* renderables,
		                                       void* infos );

		// false when the call or the world isn't found.
		bool hook( );

		static OcclusionSkip* m_instance;

		static inline Hook< int( sdk::CClientLeafSystem*, int, void*, void* ) > m_ExtractOccludedRenderables;

		// the loaded map, or null.
		sdk::worldbrushdata_t* const* m_world_brush{ };

		std::atomic< std::uint64_t > m_skipped{ };  // passes
	};

}

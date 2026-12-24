#include "occlusion_skip.h"

namespace p2sr {

	OcclusionSkip* OcclusionSkip::m_instance{ };

	bool occlusion_pass_redundant( const sdk::worldbrushdata_t* world_brush ) noexcept {
		// without a loaded world, defer to the stock pass.
		return world_brush && world_brush->numoccluders <= 0;
	}

	OcclusionSkip::~OcclusionSkip( ) {
		remove( );
	}

	bool OcclusionSkip::install( ) {
		if( m_instance || installed( ) )
			return false;

		// does that call go to the function we know?
		const marked_code_t call = sdk::CClientLeafSystem::extract_occluded_call.find( ).mark( 1 );
		if( !sdk::CClientLeafSystem::ExtractOccludedRenderables.signature( ).fits( call.lead( ) ) )
			return false;

		m_world_brush = &sdk::host_state_worldbrush;
		if( !m_world_brush )
			return false;

		m_instance = this;

		if( !m_ExtractOccludedRenderables.install_at_call< &ExtractOccludedRenderables >( call ) ) {
			m_instance    = nullptr;
			m_world_brush = nullptr;

			return false;
		}

		return true;
	}

	void OcclusionSkip::remove( ) {
		m_ExtractOccludedRenderables.remove( );
		m_enabled.store( false, std::memory_order_relaxed );
		m_world_brush = nullptr;

		if( m_instance == this )
			m_instance = nullptr;
	}

	int OcclusionSkip::ExtractOccludedRenderables( sdk::CClientLeafSystem* leaf_system, int count, void* renderables,
	                                               void* infos ) {
		// with no occluders every candidate survives in place, so the input count is exactly what the stock pass
		// would return.
		OcclusionSkip* instance = m_instance;
		if( instance && instance->enabled( ) && occlusion_pass_redundant( *instance->m_world_brush ) ) {
			instance->m_skipped.fetch_add( 1, std::memory_order_relaxed );
			return count;
		}

		return m_ExtractOccludedRenderables.original( leaf_system, count, renderables, infos );
	}

}

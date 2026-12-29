#include "occlusion_skip.h"

#include "report.h"

namespace p2sr {

	OcclusionSkip* OcclusionSkip::m_instance{ };

	bool occlusion_pass_redundant( const sdk::worldbrushdata_t* world_brush ) noexcept {
		// without a loaded world, defer to the stock pass.
		return world_brush && world_brush->numoccluders <= 0;
	}

	OcclusionSkip::OcclusionSkip( )
	    : Feature{ "occlusion_skip", "skip the occlusion pass on maps without occluders" } {
		row( "Rendering", "Skip empty occlusion pass",
		     "Skips a hidden-object check on maps that have nothing to hide behind." );
		performance( "performance_rendering" );
		goes_in( stage_t::first_frame );
	}

	OcclusionSkip::~OcclusionSkip( ) {
		remove( );
	}

	void OcclusionSkip::install( ) {
		if( !hook( ) )
			fail( "occlusion-pass signature mismatch" );
	}

	bool OcclusionSkip::hook( ) {
		const marked_code_t call = sdk::CClientLeafSystem::extract_occluded_call.find( ).mark( 1 );
		if( !sdk::client( ).contains( call.lead( ) ) )
			return false;

		m_world_brush = &sdk::host_state_worldbrush;
		if( !m_world_brush )
			return false;

		m_instance = this;

		return m_ExtractOccludedRenderables.install_at_call< &ExtractOccludedRenderables >( call );
	}

	void OcclusionSkip::remove( ) {
		m_ExtractOccludedRenderables.remove( );
		m_world_brush = nullptr;

		if( m_instance == this )
			m_instance = nullptr;
	}

	std::string OcclusionSkip::detail( ) const {
		return std::to_string( m_skipped.load( std::memory_order_relaxed ) ) + " passes skipped";
	}

	void OcclusionSkip::report( Report& report ) const {
		const bool        skips = on( ) && m_world_brush && occlusion_pass_redundant( *m_world_brush );
		const char* const word  = skips ? "skipping" : "held_for_map";

		report.state( "occlusion_skip", on( ) ? word : state_word( ) );
	}

	int OcclusionSkip::ExtractOccludedRenderables( sdk::CClientLeafSystem* leaf_system, int count, void* renderables,
	                                               void* infos ) {
		// with no occluders every candidate survives in place, so the input count is exactly what the stock pass
		// would return.
		OcclusionSkip* instance = m_instance;
		if( instance && instance->on( ) && occlusion_pass_redundant( *instance->m_world_brush ) ) {
			instance->m_skipped.fetch_add( 1, std::memory_order_relaxed );
			return count;
		}

		return m_ExtractOccludedRenderables.original( leaf_system, count, renderables, infos );
	}

}

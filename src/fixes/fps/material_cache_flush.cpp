#include "material_cache_flush.h"

#include "fixes.h"
#include "os.h"
#include "report.h"

namespace p2sr {

	MaterialCacheFlush* MaterialCacheFlush::m_instance{ };

	MaterialCacheFlush::MaterialCacheFlush( ) : SelfAdding{ "material_cache_flush", stage_t::first_frame } {
		needs< Fixes >( );
	}

	MaterialCacheFlush::~MaterialCacheFlush( ) {
		remove( );
	}

	void MaterialCacheFlush::install( ) {
		const Fixes& fixes     = get< Fixes >( );
		auto* const  materials = static_cast< sdk::CMaterialSystem* >( fixes.interfaces( ).material_system( ) );
		m_game_thread          = os::current_thread_id( );
		m_instance             = this;

		// QueuedFrames hooks ForceSingleThreaded later. a call then goes through that hook, which drains the ring first.
		if( !materials || !&sdk::CMaterialSystem::ForceSingleThreaded ||
		    !m_CacheUsedMaterials.install< &CacheUsedMaterials >( &materials->CacheUsedMaterials,
		                                                          fixes.modules( ).m_material_system ) )
			fail( "CacheUsedMaterials or ForceSingleThreaded wasn't found on this build; a material released in the "
			      "frame it runs can crash the render thread" );
	}

	void MaterialCacheFlush::remove( ) {
		m_CacheUsedMaterials.remove( );

		if( m_instance == this )
			m_instance = nullptr;
	}

	void MaterialCacheFlush::report( Report& report ) const {
		report.state( "material_cache_flush", works( ) ? "on" : "unavailable" );
	}

	void MaterialCacheFlush::CacheUsedMaterials( sdk::CMaterialSystem* materials ) {
		// run what is queued. ForceSingleThreaded returns at once when not threaded, and is fatal off the main thread.
		if( m_instance && os::current_thread_id( ) == m_instance->m_game_thread )
			sdk::CMaterialSystem::ForceSingleThreaded( materials );

		m_CacheUsedMaterials.original( materials );
	}

}

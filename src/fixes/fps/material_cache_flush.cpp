#include "material_cache_flush.h"

#include "os.h"

namespace p2sr {

	MaterialCacheFlush* MaterialCacheFlush::m_instance{ };

	MaterialCacheFlush::~MaterialCacheFlush( ) {
		remove( );
	}

	bool MaterialCacheFlush::install( const portal2_modules_t& modules, const Portal2Interfaces& interfaces ) {
		if( m_instance || m_CacheUsedMaterials.installed( ) )
			return false;

		// queued frames may hook ForceSingleThreaded later. a call then goes through that hook, which drains the ring
		// first.
		auto* const materials = static_cast< sdk::CMaterialSystem* >( interfaces.material_system( ) );
		if( !materials || !&sdk::CMaterialSystem::ForceSingleThreaded )
			return false;

		m_game_thread = os::current_thread_id( );
		m_instance    = this;

		if( m_CacheUsedMaterials.install_in_object< &CacheUsedMaterials >( &materials->CacheUsedMaterials,
		                                                                   modules.m_material_system ) )
			return true;

		m_instance = nullptr;
		return false;
	}

	void MaterialCacheFlush::remove( ) {
		m_CacheUsedMaterials.remove( );

		if( m_instance == this )
			m_instance = nullptr;
	}

	void MaterialCacheFlush::CacheUsedMaterials( sdk::CMaterialSystem* materials ) {
		// run what is queued. ForceSingleThreaded returns at once when not threaded, and is fatal off the main thread.
		if( m_instance && os::current_thread_id( ) == m_instance->m_game_thread )
			sdk::CMaterialSystem::ForceSingleThreaded( materials );

		m_CacheUsedMaterials.original( materials );
	}

}

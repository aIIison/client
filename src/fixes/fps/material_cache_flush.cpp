#include "material_cache_flush.h"

#include "address.h"
#include "fixes_signatures.h"
#include "os.h"
#include "vmt.h"

namespace p2sr {

	MaterialCacheFlush* MaterialCacheFlush::m_instance{ };

	MaterialCacheFlush::~MaterialCacheFlush( ) {
		remove( );
	}

	bool MaterialCacheFlush::install( const portal2_modules_t& modules, const Portal2Interfaces& interfaces ) {
		if( m_instance || m_cache_used.installed( ) )
			return false;

		// does this OS have the slot and the function?
		const game::fixes_signatures_t* game = game::fixes( );
		if( !game || !game->materials_cache_used_slot || !game->materials_force_single_threaded )
			return false;

		sdk::IMaterialSystem* materials = interfaces.material_system( );
		if( !materials || !modules.m_material_system )
			return false;

		// both have to be the material system's own code.
		void**        slot         = vmt_slot( materials, game->materials_cache_used_slot );
		const Address force_single = modules.m_material_system.find( game->materials_force_single_threaded );
		if( !slot || !modules.m_material_system.contains( *slot ) || !force_single )
			return false;

		// queued frames may detour ForceSingleThreaded; calling its address goes through that detour, which drains the
		// ring first.
		m_force_single = force_single.as< material_system_fn_t >( );
		m_game_thread  = os::current_thread_id( );
		m_instance     = this;

		if( !m_cache_used.install( slot, reinterpret_cast< void* >( &CacheUsedMaterials ) ) ) {
			m_instance     = nullptr;
			m_force_single = nullptr;

			return false;
		}

		return true;
	}

	void MaterialCacheFlush::remove( ) {
		m_cache_used.remove( );

		if( m_instance == this )
			m_instance = nullptr;

		m_force_single = nullptr;
	}

	void P2SR_THISCALL_HOOK MaterialCacheFlush::CacheUsedMaterials( void* self P2SR_EDX ) {
		MaterialCacheFlush* flush    = m_instance;
		const auto          original = flush ? flush->m_cache_used.previous< material_system_fn_t >( ) : nullptr;
		if( !original )
			return;

		// run what is queued. ForceSingleThreaded returns at once when not threaded, and is fatal off the main thread.
		if( flush->m_force_single && os::current_thread_id( ) == flush->m_game_thread )
			flush->m_force_single( self );

		original( self );
	}

}

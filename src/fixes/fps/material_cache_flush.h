#pragma once

#include "abi.h"
#include "hook.h"
#include "portal2_context.h"

#include <cstdint>

namespace p2sr {

	// runs the render queue before IMaterialSystem::CacheUsedMaterials, as the engine's own ReloadMaterials does
	// (docs/re/fixes.md, materials_cache_used_slot).
	//
	// with mat_queue_mode 2 its texture pass queues a draw of every listed texture. those of a material released in the
	// same frame are still listed, and gone when the draw runs, which crashed the render thread.
	class MaterialCacheFlush {
	public:
		MaterialCacheFlush( ) = default;
		~MaterialCacheFlush( );
		MaterialCacheFlush( const MaterialCacheFlush& )            = delete;
		MaterialCacheFlush& operator=( const MaterialCacheFlush& ) = delete;

		// on the game thread. false, changing nothing, when the slot or ForceSingleThreaded isn't known on this OS.
		bool install( const portal2_modules_t& modules, const Portal2Interfaces& interfaces );
		void remove( );

		bool installed( ) const noexcept {
			return m_cache_used.installed( );
		}

	private:
		using material_system_fn_t = void( P2SR_THISCALL* )( void* );

		static void P2SR_THISCALL_HOOK CacheUsedMaterials( void* self P2SR_EDX );

		static MaterialCacheFlush* m_instance;

		VmtHook m_cache_used;

		// CMaterialSystem::ForceSingleThreaded, and the one thread that may call it.
		material_system_fn_t m_force_single{ };
		std::uint32_t        m_game_thread{ };
	};

}

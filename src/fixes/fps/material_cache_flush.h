#pragma once

#include "abi.h"
#include "hook.h"
#include "portal2_context.h"

#include <cstdint>

namespace p2sr {

	// IMaterialSystem::CacheUsedMaterials (#1462). With mat_queue_mode 2 its
	// texture pass (mat_forcemanagedtextureintohardware) queues a draw of every
	// texture the texture manager lists. A material released earlier in the
	// same frame is only deleted when the render thread reaches that release,
	// so its textures are still listed: the queued draws then run on freed
	// textures. The client DLL calls CacheUsedMaterials from FrameStageNotify
	// after a network update changed its string tables, so a mid-level full
	// update that drops a video panel (a recording's start in split screen)
	// crashed the render thread. The engine's own ReloadMaterials runs the
	// queue first (ForceSingleThreaded); this does the same before every
	// threaded call. docs/re/fixes.md, materials_cache_used_slot.
	class MaterialCacheFlush {
	public:
		MaterialCacheFlush( ) = default;
		~MaterialCacheFlush( );
		MaterialCacheFlush( const MaterialCacheFlush& )            = delete;
		MaterialCacheFlush& operator=( const MaterialCacheFlush& ) = delete;

		// on the game thread. false, changing nothing, when the slot or
		// ForceSingleThreaded isn't known on this OS.
		bool install( const portal2_modules_t& modules, const Portal2Interfaces& interfaces );
		void remove( );

		bool installed( ) const noexcept {
			return m_cache_used.installed( );
		}

	private:
		using material_system_fn_t = void( P2SR_THISCALL* )( void* );

		static void P2SR_THISCALL_HOOK CacheUsedMaterials( void* self P2SR_EDX );

		static MaterialCacheFlush* m_instance;

		VmtHook              m_cache_used;
		material_system_fn_t m_force_single{ };
		std::uint32_t        m_game_thread{ };
	};

}

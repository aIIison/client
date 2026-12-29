#pragma once

#include "materialsystem/queued_contexts.h"
#include "portal2_context.h"
#include "typed_hook.h"

#include <cstdint>

namespace p2sr {

	// runs the render queue before IMaterialSystem::CacheUsedMaterials, as the engine's own ReloadMaterials does
	// (docs/re/fixes.md, CacheUsedMaterials). with mat_queue_mode 2 its texture pass queues draws of textures that may
	// be gone when they run, which crashed the render thread.
	class MaterialCacheFlush {
	public:
		MaterialCacheFlush( ) = default;
		~MaterialCacheFlush( );
		MaterialCacheFlush( const MaterialCacheFlush& )            = delete;
		MaterialCacheFlush& operator=( const MaterialCacheFlush& ) = delete;

		// on the game thread. false, changing nothing, when it or ForceSingleThreaded isn't found.
		bool install( const portal2_modules_t& modules, const Portal2Interfaces& interfaces );
		void remove( );

		bool installed( ) const noexcept {
			return m_CacheUsedMaterials.installed( );
		}

	private:
		static void CacheUsedMaterials( sdk::CMaterialSystem* materials );

		static MaterialCacheFlush* m_instance;

		static inline Hook< void( sdk::CMaterialSystem* materials ) > m_CacheUsedMaterials;

		// the one thread that may call ForceSingleThreaded.
		std::uint32_t m_game_thread{ };
	};

}

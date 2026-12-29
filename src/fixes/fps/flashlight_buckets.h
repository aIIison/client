#pragma once

#include "engine/shadow_manager.h"
#include "typed_hook.h"

#include <atomic>

namespace p2sr {

	// puts every surface element linked since the last flush back on the free list; call it after counting the flush.
	// AddElement records each sort id on its first use, so the chains of the used ones are exactly what the stock
	// RemoveAll releases. false when only the stock scan finds them all.
	bool release_used_surface_elements( sdk::CMaterialsBuckets& buckets ) noexcept;

	// flashlight_flush: empties the flashlights' material buckets without scanning every slot they ever used. replaces
	// CShadowMgr::ClearAllFlashlightMaterialBuckets, which runs twice per world-list draw in every view and walks the
	// most elements a bucket ever held.
	class FlashlightBuckets {
	public:
		~FlashlightBuckets( );

		bool install( );
		void remove( );

		void set_enabled( bool enabled ) noexcept {
			m_enabled.store( enabled, std::memory_order_relaxed );
		}

		bool enabled( ) const noexcept {
			return m_enabled.load( std::memory_order_relaxed );
		}

		bool installed( ) const noexcept {
			return m_ClearAllFlashlightMaterialBuckets.installed( ) || m_first_copy.installed( );
		}

	private:
		static void ClearAllFlashlightMaterialBuckets( sdk::CShadowMgr* manager );

		// takes the two stock RemoveAll functions from the function, or from a copy of it. false without either.
		bool take_remove_all( const found_signature_t& clear );

		// replaces the function (Windows).
		bool install_hook( );

		// makes both copies of it call ours, or neither (Linux).
		bool install_patches( );

		static FlashlightBuckets* m_instance;

		static inline Hook< void( sdk::CShadowMgr* ) > m_ClearAllFlashlightMaterialBuckets;

		BytePatch m_first_copy;
		BytePatch m_second_copy;

		// the stock RemoveAll of each list.
		using remove_all_fn_t = function_pointer_t< void( sdk::CUtlLinkedList* ) >;
		remove_all_fn_t m_remove_all_elements{ };
		remove_all_fn_t m_remove_all_sort_ids{ };

		std::atomic_bool m_enabled{ };
	};

}

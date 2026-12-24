#pragma once

#include "engine/shadow_manager.h"
#include "typed_hook.h"

#include <atomic>

namespace p2sr {

	// Linux has ClearAllFlashlightMaterialBuckets only inside two others, at their ends, with the shadow manager in
	// ebx. this is the first of the two copies, with its calls of RemoveAll for the elements and for the sort ids.
	inline constexpr Signature first_clear_copy{
	    sdk::engine, nullptr,
	    on_linux( "75 58 0F B7 93 9C 41 01 00 66 83 FA FF 74 4B 8B 83 90 41 01 00 0F B7 D2 83 EC 0C 8D 34 52 C1 E6 08 "
	              "01 F0 83 80 8C 02 00 00 01 8D B8 40 02 00 00 05 70 02 00 00 50 [1: E8 ? ? ? ?] 89 3C 24 [2: E8 ? ? "
	              "? ?]" ) };

	// puts every surface element linked since the last flush back on the free list; call it after counting the flush.
	// AddElement records each sort id on its first use, so the chains of the used ones are exactly what the stock
	// RemoveAll releases. false when only the stock scan finds them all.
	bool release_used_surface_elements( CMaterialsBuckets& buckets ) noexcept;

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
		using remove_all_fn_t = function_pointer_t< void( CUtlLinkedList* ) >;
		remove_all_fn_t m_remove_all_elements{ };
		remove_all_fn_t m_remove_all_sort_ids{ };

		std::atomic_bool m_enabled{ };
	};

}

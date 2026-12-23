#pragma once

#include "abi.h"
#include "address.h"
#include "hook.h"
#include "interfaces/shadow.h"
#include "portal2_context.h"

#include <atomic>

namespace p2sr {

	// puts every surface element linked since the last flush back on the free list. call it after counting the
	// flush. false when only the stock scan finds them all.
	//
	// AddElement makes each new element the head of its sort id's chain and records the sort id on its first use,
	// so the chains of the used sort ids are exactly what the stock RemoveAll releases.
	bool release_used_surface_elements( CMaterialsBuckets& buckets ) noexcept;

	// flashlight_flush: empties the flashlights' material buckets without scanning every slot they ever used.
	//
	// replaces CShadowMgr::ClearAllFlashlightMaterialBuckets. the engine flushes every flashlight's buckets twice
	// per world-list draw in every view, and each stock flush walks the most elements the bucket ever held.
	class FlashlightBuckets {
	public:
		~FlashlightBuckets( );

		bool install( const portal2_modules_t& modules );
		void remove( );

		void set_enabled( bool enabled ) noexcept {
			m_enabled.store( enabled, std::memory_order_relaxed );
		}

		bool enabled( ) const noexcept {
			return m_enabled.load( std::memory_order_relaxed );
		}

		bool installed( ) const noexcept {
			return m_entry.installed( ) || m_inline[ 0 ].installed( );
		}

	private:
		using remove_all_fn_t = void( P2SR_THISCALL* )( CUtlLinkedList* );

		static void P2SR_THISCALL_HOOK ClearAll( sdk::CShadowMgr* manager P2SR_EDX );

		// replaces the whole function at its entry (Windows).
		bool patch_entry( Address clear );

		// rewrites one inlined copy of the clear (Linux); false when it can't.
		bool patch_inline( BytePatch& patch, Address site, std::ptrdiff_t epilogue, std::ptrdiff_t push );

		static FlashlightBuckets* m_instance;

		// the function's entry (Windows), or its two inlined copies (Linux).
		BytePatch m_entry;
		BytePatch m_inline[ 2 ];

		// the stock RemoveAll of each list.
		remove_all_fn_t m_remove_all_elements{ };
		remove_all_fn_t m_remove_all_sort_ids{ };

		std::atomic_bool m_enabled{ };
	};

}

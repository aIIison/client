#pragma once

#include "abi.h"
#include "address.h"
#include "hook.h"
#include "interfaces/shadow.h"
#include "portal2_context.h"

#include <atomic>

namespace p2sr {

	// return every surface element linked since the last flush to the free list.
	// AddElement makes each new element the head of its sort id's chain and
	// records the sort id on its first use, so the chains of the used sort ids
	// are exactly the elements the stock multilist RemoveAll would release
	// after scanning every slot ever allocated. call after incrementing the
	// flush count; returns false when only the stock scan is exact.
	bool release_used_surface_elements( material_buckets_t& buckets ) noexcept;

	// replaces CShadowMgr::ClearAllFlashlightMaterialBuckets. the engine flushes
	// every flashlight's buckets twice per world-list draw for every view, and
	// the stock flush costs the bucket's allocation high-water mark each time.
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
		using remove_all_fn_t = void( P2SR_THISCALL* )( utl_linked_list_t* );

		static void P2SR_THISCALL_HOOK ClearAll( sdk::CShadowMgr* manager P2SR_EDX );

		// rewrites one inlined copy of the clear; false when it can't.
		bool patch_inline( BytePatch& patch, Address site, std::ptrdiff_t epilogue, std::ptrdiff_t push );

		static FlashlightBuckets* m_instance;

		BytePatch        m_entry;        // the function's entry (Windows)
		BytePatch        m_inline[ 2 ];  // the inlined copies (Linux)
		remove_all_fn_t  m_remove_all_elements{ };
		remove_all_fn_t  m_remove_all_sort_ids{ };
		std::atomic_bool m_enabled{ };
	};

}

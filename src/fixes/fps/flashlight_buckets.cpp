#include "flashlight_buckets.h"

#include "address.h"
#include "fixes_signatures.h"
#include "x86.h"

#include <vector>

namespace p2sr {

	FlashlightBuckets* FlashlightBuckets::m_instance{ };

	bool release_used_surface_elements( CMaterialsBuckets& buckets ) noexcept {
		// the buckets and every sort id start with a flush count of -1, so before the first flush AddElement links
		// surfaces without recording their sort id. only the stock full scan can find those.
		if( buckets.m_flush_count == 0 )
			return false;

		CUtlLinkedList& used     = buckets.m_UsedSortIDs;
		CUtlLinkedList& elements = buckets.m_elements;
		auto*           sort_ids = reinterpret_cast< sort_id_node_t* >( used.m_pMemory );
		auto*           surfaces = reinterpret_cast< surface_node_t* >( elements.m_pMemory );

		// follow the chain of every sort id that was used.
		std::uint16_t used_index = used.m_Head;

		while( used_index != invalid_list_index ) {
			const std::uint16_t sort_id = sort_ids[ used_index ].m_Element;
			std::uint16_t       element = buckets.m_sort_info[ sort_id ].m_head;

			// a free node points at itself and chains through m_Next, exactly as the stock RemoveAll leaves it.
			while( element != invalid_list_index ) {
				surface_node_t&     node = surfaces[ element ];
				const std::uint16_t next = node.m_Next;

				node.m_Previous      = element;
				node.m_Next          = elements.m_FirstFree;
				elements.m_FirstFree = element;

				element = next;
			}

			used_index = sort_ids[ used_index ].m_Next;
		}

		// the list itself is empty now.
		elements.m_Head         = invalid_list_index;
		elements.m_Tail         = invalid_list_index;
		elements.m_ElementCount = 0;

		return true;
	}

	FlashlightBuckets::~FlashlightBuckets( ) {
		remove( );
	}

	bool FlashlightBuckets::install( const portal2_modules_t& modules ) {
		if( m_instance || m_entry.installed( ) )
			return false;

		const game::fixes_signatures_t* game = game::fixes( );
		if( !modules.m_engine || !game || !game->flashlight_bucket_flush )
			return false;

		// the signature spans the whole function, so its own bytes verify every shadow-manager and bucket offset
		// used below.
		const Address clear = modules.m_engine.find( game->flashlight_bucket_flush );
		if( !clear )
			return false;

		// the two stock RemoveAll functions it calls.
		m_remove_all_elements = clear.rel32( game->xref_flashlight_elements_remove_all ).as< remove_all_fn_t >( );
		m_remove_all_sort_ids = clear.rel32( game->xref_flashlight_sort_ids_remove_all ).as< remove_all_fn_t >( );
		if( !m_remove_all_elements || !m_remove_all_sort_ids )
			return false;

		// one function to replace?
		if( !game->flashlight_bucket_flush_second )
			return patch_entry( clear );

		// inlined twice (Linux): both copies are rewritten, or neither.
		const Address second = modules.m_engine.find( game->flashlight_bucket_flush_second );
		m_instance           = this;

		if( !second ||
		    !patch_inline( m_inline[ 0 ], clear, game->flashlight_bucket_flush_epilogue,
		                   game->flashlight_bucket_flush_push ) ||
		    !patch_inline( m_inline[ 1 ], second, game->flashlight_bucket_flush_second_epilogue,
		                   game->flashlight_bucket_flush_push ) ) {
			m_inline[ 0 ].remove( );
			m_inline[ 1 ].remove( );
			m_instance = nullptr;

			return false;
		}

		return true;
	}

	bool FlashlightBuckets::patch_entry( Address clear ) {
		// push ebx; mov ebx, ecx; cmp byte ptr [ebx+...]: as long as the jump that replaces it.
		const std::vector< std::uint8_t > expected{ 0x53, 0x8b, 0xd9, 0x80, 0xbb };

		// jump to ClearAll instead.
		const Address                     target{ reinterpret_cast< void* >( &ClearAll ) };
		const std::vector< std::uint8_t > replacement = x86::relative_jump( clear, target );
		if( replacement.size( ) != expected.size( ) )
			return false;

		m_instance = this;

		if( !m_entry.install( clear.as< void* >( ), expected, replacement ) ) {
			m_instance = nullptr;
			return false;
		}

		return true;
	}

	bool FlashlightBuckets::patch_inline( BytePatch& patch, Address site, std::ptrdiff_t epilogue,
	                                      std::ptrdiff_t push ) {
		// push <register>; call ClearAll; add esp, 4; jmp <epilogue>: the fix does the clear's own check of the
		// single-pass flag and its loop, and the function returns as it did after its loop.
		constexpr std::size_t length = 1 + 5 + 3 + 5;

		// is it a push of one register, and is there room before the epilogue?
		if( push < 0x50 || push > 0x57 || epilogue < static_cast< std::ptrdiff_t >( length ) )
			return false;

		// the call and the jump, each for where it will stand.
		const Address                     target{ reinterpret_cast< void* >( &ClearAll ) };
		const std::vector< std::uint8_t > call = x86::relative_call( site.add( 1 ), target );
		const std::vector< std::uint8_t > jump = x86::relative_jump( site.add( 9 ), site.add( epilogue ) );
		if( call.size( ) != 5 || jump.size( ) != 5 )
			return false;

		// put the four instructions together.
		std::vector< std::uint8_t > replacement{ static_cast< std::uint8_t >( push ) };
		replacement.insert( replacement.end( ), call.begin( ), call.end( ) );
		replacement.insert( replacement.end( ), { 0x83, 0xc4, 0x04 } );
		replacement.insert( replacement.end( ), jump.begin( ), jump.end( ) );

		// the bytes there now, as the signature matched them.
		const std::uint8_t*               bytes = site.as< const std::uint8_t* >( );
		const std::vector< std::uint8_t > expected( bytes, bytes + length );

		return patch.install( site.as< void* >( ), expected, replacement );
	}

	void FlashlightBuckets::remove( ) {
		m_entry.remove( );
		m_inline[ 0 ].remove( );
		m_inline[ 1 ].remove( );
		m_enabled.store( false, std::memory_order_relaxed );

		if( m_instance == this )
			m_instance = nullptr;
	}

	void P2SR_THISCALL_HOOK FlashlightBuckets::ClearAll( sdk::CShadowMgr* manager P2SR_EDX ) {
		FlashlightBuckets* instance = m_instance;
		if( !instance )
			return;

		// single-pass flashlight mode never fills the per-flashlight buckets.
		if( manager->m_bSinglePassFlashlight )
			return;

		const bool used_only = instance->enabled( );
		auto*      states    = reinterpret_cast< sdk::flashlight_node_t* >( manager->m_FlashlightStates.m_pMemory );

		// flush every flashlight's buckets, as CMaterialsBuckets::Flush does.
		std::uint16_t flashlight = manager->m_FlashlightStates.m_Head;

		while( flashlight != invalid_list_index ) {
			CMaterialsBuckets& buckets = states[ flashlight ].m_Element.m_MaterialBuckets;
			++buckets.m_flush_count;

			// the stock scan, unless the used elements alone were enough.
			if( !used_only || !release_used_surface_elements( buckets ) )
				instance->m_remove_all_elements( &buckets.m_elements );

			instance->m_remove_all_sort_ids( &buckets.m_UsedSortIDs );
			flashlight = states[ flashlight ].m_Next;
		}
	}

}

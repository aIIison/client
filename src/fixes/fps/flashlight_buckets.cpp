#include "flashlight_buckets.h"

#include "x86.h"

#include <vector>

namespace p2sr {

	FlashlightBuckets* FlashlightBuckets::m_instance{ };

	namespace {
		// writes push ebx; call clear; add esp, 4; jmp <the copy's end> over a copy's start: ours does the check of the
		// single-pass flag and the loop, and the function returns as it did after them.
		bool call_instead( BytePatch& patch, Address copy, Address end, void* clear ) {
			const std::vector< std::uint8_t > call = x86::relative_call( copy.add( 1 ), Address{ clear } );
			const std::vector< std::uint8_t > jump = x86::relative_jump( copy.add( 9 ), end );
			if( call.size( ) != x86::branch_size || jump.size( ) != x86::branch_size )
				return false;

			// put the four instructions together.
			std::vector< std::uint8_t > replacement{ x86::push_ebx };
			replacement.insert( replacement.end( ), call.begin( ), call.end( ) );
			replacement.insert( replacement.end( ), { x86::arithmetic_rm_imm8, x86::add_esp, 4 } );
			replacement.insert( replacement.end( ), jump.begin( ), jump.end( ) );

			// the bytes there now, as the signature matched them.
			const auto*                       bytes = copy.as< const std::uint8_t* >( );
			const std::vector< std::uint8_t > expected( bytes, bytes + replacement.size( ) );

			return patch.install( copy.as< void* >( ), expected, replacement );
		}
	}

	bool release_used_surface_elements( sdk::CMaterialsBuckets& buckets ) noexcept {
		// the buckets and every sort id start with a flush count of -1, so before the first flush AddElement links
		// surfaces without recording their sort id. only the stock full scan can find those.
		if( buckets.m_flush_count == 0 )
			return false;

		sdk::CUtlLinkedList& used     = buckets.m_UsedSortIDs;
		sdk::CUtlLinkedList& elements = buckets.m_elements;
		auto*                sort_ids = reinterpret_cast< sdk::sort_id_node_t* >( used.m_pMemory );
		auto*                surfaces = reinterpret_cast< sdk::surface_node_t* >( elements.m_pMemory );

		// follow the chain of every sort id that was used.
		std::uint16_t used_index = used.m_Head;

		while( used_index != sdk::invalid_list_index ) {
			const std::uint16_t sort_id = sort_ids[ used_index ].m_Element;
			std::uint16_t       element = buckets.m_sort_info[ sort_id ].m_head;

			// a free node points at itself and chains through m_Next, exactly as the stock RemoveAll leaves it.
			while( element != sdk::invalid_list_index ) {
				sdk::surface_node_t& node = surfaces[ element ];
				const std::uint16_t  next = node.m_Next;

				node.m_Previous      = element;
				node.m_Next          = elements.m_FirstFree;
				elements.m_FirstFree = element;

				element = next;
			}

			used_index = sort_ids[ used_index ].m_Next;
		}

		// the list itself is empty now.
		elements.m_Head         = sdk::invalid_list_index;
		elements.m_Tail         = sdk::invalid_list_index;
		elements.m_ElementCount = 0;

		return true;
	}

	FlashlightBuckets::FlashlightBuckets( )
	    : Feature{ "flashlight_flush", "flush flashlight surface buckets in O(used)" } {
		row( "Rendering", "Faster flashlight flush", "Speeds up drawing lit surfaces in rooms with many lights." );
		performance( "performance_rendering" );
		goes_in( stage_t::first_frame );
	}

	FlashlightBuckets::~FlashlightBuckets( ) {
		remove( );
	}

	void FlashlightBuckets::install( ) {
		m_instance = this;

		if( !install_hook( ) && !install_patches( ) )
			fail( "flashlight-bucket signature mismatch" );
	}

	bool FlashlightBuckets::take_remove_all( const found_signature_t& clear ) {
		m_remove_all_elements = clear.mark( 1 ).lead( ).as< remove_all_fn_t >( );
		m_remove_all_sort_ids = clear.mark( 2 ).lead( ).as< remove_all_fn_t >( );

		return m_remove_all_elements && m_remove_all_sort_ids;
	}

	bool FlashlightBuckets::install_hook( ) {
		// the signature spans the whole function, so its own bytes verify every shadow-manager and bucket offset used
		// below.
		const auto clear = &sdk::CShadowMgr::ClearAllFlashlightMaterialBuckets;

		return take_remove_all( clear ) &&
		       m_ClearAllFlashlightMaterialBuckets.install< &ClearAllFlashlightMaterialBuckets >( clear );
	}

	bool FlashlightBuckets::install_patches( ) {
		// the second is only looked for: the same two functions are called there.
		const found_signature_t first  = sdk::CShadowMgr::first_clear_copy.find( );
		const found_signature_t second = sdk::CShadowMgr::second_clear_copy.find( );
		if( !second || !take_remove_all( first ) )
			return false;

		void* const clear = reinterpret_cast< void* >( &ClearAllFlashlightMaterialBuckets );
		if( call_instead( m_first_copy, first.m_address, sdk::CShadowMgr::end_of_first( first.m_address ), clear ) &&
		    call_instead( m_second_copy, second.m_address, sdk::CShadowMgr::end_of_second( second.m_address ), clear ) )
			return true;

		m_first_copy.remove( );
		m_second_copy.remove( );

		return false;
	}

	void FlashlightBuckets::remove( ) {
		m_ClearAllFlashlightMaterialBuckets.remove( );
		m_first_copy.remove( );
		m_second_copy.remove( );

		if( m_instance == this )
			m_instance = nullptr;
	}

	void FlashlightBuckets::ClearAllFlashlightMaterialBuckets( sdk::CShadowMgr* manager ) {
		FlashlightBuckets* instance = m_instance;
		if( !instance ) {
			m_ClearAllFlashlightMaterialBuckets.original( manager );
			return;
		}

		// single-pass flashlight mode never fills the per-flashlight buckets.
		if( manager->m_bSinglePassFlashlight )
			return;

		const bool used_only = instance->on( );
		auto*      states    = reinterpret_cast< sdk::flashlight_node_t* >( manager->m_FlashlightStates.m_pMemory );

		// flush every flashlight's buckets, as CMaterialsBuckets::Flush does.
		std::uint16_t flashlight = manager->m_FlashlightStates.m_Head;

		while( flashlight != sdk::invalid_list_index ) {
			sdk::CMaterialsBuckets& buckets = states[ flashlight ].m_Element.m_MaterialBuckets;
			++buckets.m_flush_count;

			// the stock scan, unless the used elements alone were enough.
			if( !used_only || !release_used_surface_elements( buckets ) )
				instance->m_remove_all_elements( &buckets.m_elements );

			instance->m_remove_all_sort_ids( &buckets.m_UsedSortIDs );
			flashlight = states[ flashlight ].m_Next;
		}
	}

}

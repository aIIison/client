#include "flashlight_buckets.h"

#include "x86.h"

#include <vector>

namespace p2sr {

	FlashlightBuckets* FlashlightBuckets::m_instance{ };

	namespace {
		// Linux has the function only inside two others, at their ends, with the shadow manager in ebx. each copy of
		// it, with its calls of RemoveAll for the elements and for the sort ids, and how far its end is from its start.
		constexpr Signature first_copy{
		    sdk::engine, nullptr,
		    on_linux( "75 58 0F B7 93 9C 41 01 00 66 83 FA FF 74 4B 8B 83 90 41 01 00 0F B7 D2 83 EC 0C 8D 34 52 C1 E6 "
		              "08 01 F0 83 80 8C 02 00 00 01 8D B8 40 02 00 00 05 70 02 00 00 50 [1: E8 ? ? ? ?] 89 3C 24 [2: "
		              "E8 ? ? ? ?]" ) };
		constexpr Signature second_copy{
		    sdk::engine, nullptr,
		    on_linux( "80 BB B8 41 01 00 00 75 55 0F B7 93 9C 41 01 00 66 83 FA FF 74 48 8D 76 00 0F B7 D2 83 EC 0C 8D "
		              "34 52 C1 E6 08 01 F0 83 80 8C 02 00 00 01 8D B8 40 02 00 00 05 70 02 00 00 50 E8 ? ? ? ? 89 3C "
		              "24 E8 ? ? ? ?" ) };
		constexpr std::ptrdiff_t first_copy_end{ 0x5a };
		constexpr std::ptrdiff_t second_copy_end{ 0x5e };

		// writes push ebx; call clear; add esp, 4; jmp <the copy's end> over a copy's start: ours does the check of the
		// single-pass flag and the loop, and the function returns as it did after them.
		bool call_instead( BytePatch& patch, Address copy, std::ptrdiff_t end, void* clear ) {
			const std::vector< std::uint8_t > call = x86::relative_call( copy.add( 1 ), Address{ clear } );
			const std::vector< std::uint8_t > jump = x86::relative_jump( copy.add( 9 ), copy.add( end ) );
			if( call.size( ) != x86::branch_size || jump.size( ) != x86::branch_size )
				return false;

			// put the four instructions together.
			std::vector< std::uint8_t > replacement{ 0x53 };
			replacement.insert( replacement.end( ), call.begin( ), call.end( ) );
			replacement.insert( replacement.end( ), { 0x83, 0xc4, 0x04 } );
			replacement.insert( replacement.end( ), jump.begin( ), jump.end( ) );

			// the bytes there now, as the signature matched them.
			const auto*                       bytes = copy.as< const std::uint8_t* >( );
			const std::vector< std::uint8_t > expected( bytes, bytes + replacement.size( ) );

			return patch.install( copy.as< void* >( ), expected, replacement );
		}
	}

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

	bool FlashlightBuckets::install( ) {
		if( m_instance || installed( ) )
			return false;

		m_instance = this;
		if( install_hook( ) || install_patches( ) )
			return true;

		m_instance = nullptr;
		return false;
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
		const found_signature_t first  = first_copy.find( );
		const found_signature_t second = second_copy.find( );
		if( !second || !take_remove_all( first ) )
			return false;

		void* const clear = reinterpret_cast< void* >( &ClearAllFlashlightMaterialBuckets );
		if( call_instead( m_first_copy, first.m_address, first_copy_end, clear ) &&
		    call_instead( m_second_copy, second.m_address, second_copy_end, clear ) )
			return true;

		m_first_copy.remove( );
		m_second_copy.remove( );

		return false;
	}

	void FlashlightBuckets::remove( ) {
		m_ClearAllFlashlightMaterialBuckets.remove( );
		m_first_copy.remove( );
		m_second_copy.remove( );
		m_enabled.store( false, std::memory_order_relaxed );

		if( m_instance == this )
			m_instance = nullptr;
	}

	void FlashlightBuckets::ClearAllFlashlightMaterialBuckets( sdk::CShadowMgr* manager ) {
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

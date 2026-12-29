#pragma once

#include "tier1/utl_containers.h"

#include <cstddef>
#include <cstdint>

namespace p2sr::sdk {

	// engine CMaterialsBuckets< SurfaceHandle_t >::MaterialSortInfo_t.
	struct MaterialSortInfo_t {
		int           m_flush_count;
		std::uint16_t m_head;
		std::uint16_t m_padding;
	};
	static_assert( sizeof( MaterialSortInfo_t ) == 8, "MaterialSortInfo_t ABI changed" );

	// engine CMaterialsBuckets< SurfaceHandle_t > (MaterialBuckets.h): a flashlight's list of world surfaces, grouped
	// by material sort id.
	struct CMaterialsBuckets {
		CUtlLinkedList      m_UsedSortIDs;
		MaterialSortInfo_t* m_sort_info;
		int                 m_sort_info_allocation_count;
		int                 m_sort_info_grow_size;
		int                 m_sort_info_size;
		void*               m_sort_info_debug_elements;
		CUtlLinkedList      m_elements;
		int                 m_flush_count;
	};

	using sort_id_node_t = UtlLinkedListElem_t< std::uint16_t >;
	using surface_node_t = UtlLinkedListElem_t< void* >;

	static_assert( sizeof( sort_id_node_t ) == 6, "CUtlLinkedList< unsigned short > node ABI changed" );
	static_assert( sizeof( surface_node_t ) == 8, "CUtlLinkedList< SurfaceHandle_t > node ABI changed" );
	static_assert( offsetof( CMaterialsBuckets, m_elements ) == 0x30, "CMaterialsBuckets ABI changed" );
	static_assert( offsetof( CMaterialsBuckets, m_flush_count ) == 0x4c, "CMaterialsBuckets ABI changed" );

}

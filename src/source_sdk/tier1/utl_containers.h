#pragma once

#include <cstddef>
#include <cstdint>

namespace p2sr::sdk {

	// tier1 CUtlLinkedList< T, unsigned short > header in build 23973718.
	struct CUtlLinkedList {
		std::uint8_t* m_pMemory;
		int           m_nAllocationCount;
		int           m_nGrowSize;
		std::uint16_t m_Head;
		std::uint16_t m_Tail;
		std::uint16_t m_FirstFree;
		std::uint16_t m_ElementCount;
		std::uint16_t m_NumAlloced;
		std::uint16_t m_LastAlloc;
		void*         m_pElements;
	};

	// tier1 CUtlVector< T >, under the public SDK's field names.
	template < typename element_t >
	struct CUtlVector {
		element_t* m_pMemory;
		int        m_nAllocationCount;
		int        m_nGrowSize;
		int        m_Size;
		element_t* m_pElements;  // a debugger's copy of m_pMemory
	};

	static_assert( sizeof( CUtlVector< int > ) == 0x14, "CUtlVector ABI changed" );

	// tier1 CUtlString: a block of memory of its own with the text and its terminator, null for an empty one.
	struct CUtlString {
		char* m_pMemory;
		int   m_nAllocationCount;
		int   m_nGrowSize;
		int   m_nActualLength;  // with the terminator
	};

	static_assert( sizeof( CUtlString ) == 0x10, "CUtlString ABI changed" );

	// one list node: the element, then the previous and next indices. a free node points at itself through m_Previous
	// and at the next free one through m_Next.
	template < typename element_t >
	struct UtlLinkedListElem_t {
		element_t     m_Element;
		std::uint16_t m_Previous;
		std::uint16_t m_Next;
	};

	static_assert( sizeof( CUtlLinkedList ) == 0x1c, "CUtlLinkedList ABI changed" );

	inline constexpr std::uint16_t invalid_list_index{ 0xffff };

	// tier1 CUtlMap< key, value > with 16-bit indices, and one node of its red-black tree (the public SDK's
	// utlrbtree.h).
	template < typename key_t, typename element_t >
	struct UtlRBTreeNode_t {
		std::uint16_t m_Left;
		std::uint16_t m_Right;
		std::uint16_t m_Parent;
		std::uint16_t m_Tag;
		key_t         key;
		element_t     elem;
	};

	template < typename key_t, typename element_t >
	struct CUtlMap {
		void*                                m_LessFunc;
		UtlRBTreeNode_t< key_t, element_t >* m_pMemory;
		int                                  m_nAllocationCount;
		int                                  m_nGrowSize;
		std::uint16_t                        m_Root;
		std::uint16_t                        m_NumElements;
	};

	using utl_pointer_map_t = CUtlMap< void*, void* >;
	static_assert( offsetof( utl_pointer_map_t, m_pMemory ) == 0x04, "CUtlMap ABI changed" );
	static_assert( offsetof( utl_pointer_map_t, m_Root ) == 0x10, "CUtlMap ABI changed" );
	static_assert( sizeof( UtlRBTreeNode_t< void*, void* > ) == 0x10, "CUtlMap ABI changed" );

}

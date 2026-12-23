#pragma once

#include "abi.h"

#include <cstddef>

// a stand-in for one of the game's C++ objects, for tests of the wrappers in
// engine/interfaces/.
namespace p2sr::tests {
	// its first word points at its vtable, as the game's do. A slot a test uses holds one of the
	// note stubs below, which records the slot and the call's first argument, and answers with the
	// object's result for that slot. Each stub names the arguments its slot takes: a thiscall callee
	// pops its own, so a stub with the wrong count unbalances the stack.
	struct fake_object_t {
		static constexpr std::size_t slot_count{ 64 };

		void** m_vtable{ m_table };
		void*  m_table[ slot_count ]{ };
		void*  m_results[ slot_count ]{ };
		int    m_slot{ -1 };
		void*  m_argument{ };

		fake_object_t( )                                 = default;
		fake_object_t( const fake_object_t& )            = delete;
		fake_object_t& operator=( const fake_object_t& ) = delete;

		// whether the last call reached this slot with this first argument.
		bool called( std::size_t slot, const void* argument = nullptr ) const noexcept {
			return m_slot == static_cast< int >( slot ) && m_argument == argument;
		}
	};

	inline void* note_call( void* self, std::size_t slot, void* argument ) {
		auto* fake       = static_cast< fake_object_t* >( self );
		fake->m_slot     = static_cast< int >( slot );
		fake->m_argument = argument;

		return fake->m_results[ slot ];
	}

	template < std::size_t slot >
	void* P2SR_THISCALL_HOOK note0( void* self P2SR_EDX ) {
		return note_call( self, slot, nullptr );
	}

	template < std::size_t slot >
	void* P2SR_THISCALL_HOOK note1( void* self P2SR_EDX, void* first ) {
		return note_call( self, slot, first );
	}

	template < std::size_t slot >
	void* P2SR_THISCALL_HOOK note2( void* self P2SR_EDX, void* first, void* ) {
		return note_call( self, slot, first );
	}

	template < std::size_t slot >
	void* P2SR_THISCALL_HOOK note3( void* self P2SR_EDX, void* first, void*, void* ) {
		return note_call( self, slot, first );
	}

}

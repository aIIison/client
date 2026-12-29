#pragma once

#include "abi.h"
#include "server/datamap.h"
#include "server/variant.h"

#include <cstddef>
#include <cstdint>
#include <cstring>

// a stand-in for one of the game's C++ objects, for tests of the declarations
// in source_sdk/.
namespace p2sr::tests {
	// the same table, read back so that the compiler can't know which functions are in it. GCC could inline a known
	// one, and as our call has no __edx, every argument after the object would land one parameter too early.
	inline void** hidden_table( void** table ) {
		void** volatile pointer = table;
		return pointer;
	}

	// its first word points at its vtable, as the game's do. A slot a test uses holds a note stub, which records the
	// slot and first argument and answers with that slot's result. Each stub names the arguments its slot takes: a
	// thiscall callee pops its own, so a wrong count unbalances the stack.
	struct fake_object_t {
		static constexpr std::size_t slot_count{ 64 };

		void** m_vtable{ hidden_table( m_table ) };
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
	void* __fastcall note0( void* self, __edx ) {
		return note_call( self, slot, nullptr );
	}

	template < std::size_t slot >
	void* __fastcall note1( void* self, __edx, void* first ) {
		return note_call( self, slot, first );
	}

	template < std::size_t slot >
	void* __fastcall note2( void* self, __edx, void* first, void* ) {
		return note_call( self, slot, first );
	}

	template < std::size_t slot >
	void* __fastcall note3( void* self, __edx, void* first, void*, void* ) {
		return note_call( self, slot, first );
	}

	// a server entity laid out by the test: its bytes, and the data map that says what is where in them.
	template < typename value_t >
	void put( std::uint8_t* base, std::ptrdiff_t offset, value_t value ) {
		std::memcpy( base + offset, &value, sizeof( value ) );
	}

	inline sdk::typedescription_t data_field( const char* name, sdk::fieldtype_t type, std::int32_t offset,
	                                          const sdk::datamap_t* embedded   = nullptr,
	                                          const void*           operations = nullptr ) {
		sdk::typedescription_t field{ };
		field.fieldType       = type;
		field.fieldName       = name;
		field.fieldOffset     = offset;
		field.pSaveRestoreOps = operations;
		field.td              = embedded;

		return field;
	}
}

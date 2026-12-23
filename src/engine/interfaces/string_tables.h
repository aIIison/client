#pragma once

#include "interface.h"
#include "virtual_table.h"

#include <cstddef>

namespace p2sr::sdk {

	// names (models, sounds, entity classes, ...) that the server and its clients refer to by index, each with a little
	// data. the server only ever adds to one (docs/re/savestates_online.md, "The string tables").
	class INetworkStringTable final : public Interface {
	public:
		static constexpr std::size_t get_table_name_slot{ os::destructor_slots };
		static constexpr std::size_t get_num_strings_slot{ os::destructor_slots + 2 };
		static constexpr std::size_t add_string_slot{ os::destructor_slots + 7 };
		static constexpr std::size_t get_string_slot{ os::destructor_slots + 8 };
		static constexpr std::size_t set_string_user_data_slot{ os::destructor_slots + 9 };
		static constexpr std::size_t get_string_user_data_slot{ os::destructor_slots + 10 };

		const char* GetTableName( ) {
			return call_virtual< const char* >( this, get_table_name_slot );
		}

		int GetNumStrings( ) {
			return call_virtual< int >( this, get_num_strings_slot );
		}

		// adds a name and returns its index, or 0xffff when the table is full.
		int AddString( bool server, const char* name, int size, const void* data ) {
			return call_virtual< int, bool, const char*, int, const void* >( this, add_string_slot, server, name, size,
			                                                                 data );
		}

		const char* GetString( int index ) {
			return call_virtual< const char*, int >( this, get_string_slot, index );
		}

		// sends the entry to the clients again when the data differs.
		void SetStringUserData( int index, int size, const void* data ) {
			call_virtual< void, int, int, const void* >( this, set_string_user_data_slot, index, size, data );
		}

		const void* GetStringUserData( int index, int* size ) {
			return call_virtual< const void*, int, int* >( this, get_string_user_data_slot, index, size );
		}
	};

	// VEngineServerStringTable001: the server's string tables.
	class INetworkStringTableContainer final : public Interface {
	public:
		static constexpr const char* version{ "VEngineServerStringTable001" };
		static constexpr std::size_t get_table_slot{ os::destructor_slots + 3 };
		static constexpr std::size_t get_num_tables_slot{ os::destructor_slots + 4 };

		INetworkStringTable* GetTable( int index ) {
			return call_virtual< INetworkStringTable*, int >( this, get_table_slot, index );
		}

		int GetNumTables( ) {
			return call_virtual< int >( this, get_num_tables_slot );
		}
	};

}

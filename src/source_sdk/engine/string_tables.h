#pragma once

#include "interface.h"
#include "virtual.h"

namespace p2sr::sdk {

	// names (models, sounds, entity classes, ...) that the server and its clients refer to by index, each with a little
	// data. the server only ever adds to one (docs/re/savestates_online.md, "The string tables").
	class INetworkStringTable final : public Interface {
	public:
		// after a destructor.
		union {
			Virtual< const char*( ), 1, on_linux( 2 ) > GetTableName;
			Virtual< int( ), 3, on_linux( 4 ) >         GetNumStrings;

			// adds a name and returns its index, or 0xffff when the table is full.
			Virtual< int( bool server, const char* name, int size, const void* data ), 8, on_linux( 9 ) > AddString;

			Virtual< const char*( int index ), 9, on_linux( 10 ) > GetString;

			// sends the entry to the clients again when the data differs.
			Virtual< void( int index, int size, const void* data ), 10, on_linux( 11 ) > SetStringUserData;
			Virtual< const void*( int index, int* size ), 11, on_linux( 12 ) >           GetStringUserData;
		};
	};
	static_assert( sizeof( INetworkStringTable ) == 1, "nothing may stand before a Virtual" );

	// VEngineServerStringTable001: the server's string tables.
	class INetworkStringTableContainer final : public Interface {
	public:
		static constexpr const char* version{ "VEngineServerStringTable001" };

		// after a destructor too.
		union {
			Virtual< INetworkStringTable*( int index ), 4, on_linux( 5 ) > GetTable;
			Virtual< int( ), 5, on_linux( 6 ) >                            GetNumTables;
		};
	};
	static_assert( sizeof( INetworkStringTableContainer ) == 1, "nothing may stand before a Virtual" );

}

#pragma once

#include "exported.h"
#include "game_modules.h"
#include "interface.h"
#include "virtual.h"

#include <cstdint>

namespace p2sr::sdk {

	// the symbol table that KeyValues names are looked up in. a name has one case-insensitive symbol, and one
	// case-sensitive symbol per spelling. it has no virtual destructor, so the slots are the same on Windows and Linux
	// (docs/re/coop_lobby.md).
	class IKeyValuesSystem final : public Interface {
	public:
		union {
			// a block for a KeyValues, from their own pool.
			Virtual< void*( int size ), 1, windows_only >    AllocKeyValuesMemory;
			Virtual< void( void* memory ), 2, windows_only > FreeKeyValuesMemory;

			// a name's case-insensitive symbol. create adds a name that isn't there yet.
			Virtual< std::int32_t( const char* name, bool create ), 3 > GetSymbolForString;

			// the name a symbol stands for; null when unknown.
			Virtual< const char*( std::int32_t symbol ), 4 > GetStringForSymbol;

			// a name's case-sensitive symbol. its case-insensitive symbol is written to case_insensitive.
			Virtual< std::int32_t( std::int32_t& case_insensitive, const char* name, bool create ), 9 >
			    GetSymbolForStringCaseSensitive;
		};
	};
	static_assert( sizeof( IKeyValuesSystem ) == 1, "nothing may stand before a Virtual" );

	// the game's one.
	inline constexpr Exported< Free< IKeyValuesSystem*( ) > > KeyValuesSystem{ vstdlib, "KeyValuesSystem" };

}

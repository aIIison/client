#pragma once

#include "interface.h"

#include <cstdint>

namespace p2sr::sdk {

	// KeyValuesSystem (vstdlib): the symbol table that KeyValues names are looked up in. a name has one
	// case-insensitive symbol, and one case-sensitive symbol per spelling. the export that returns it is named
	// in the frontend's signature table.
	class IKeyValuesSystem final : public Interface {
	public:
		static constexpr std::size_t symbol_for_string_slot{ 3 };
		static constexpr std::size_t string_for_symbol_slot{ 4 };
		static constexpr std::size_t symbol_for_string_case_slot{ 9 };

		// a name's case-insensitive symbol. create adds a name that isn't there yet.
		std::int32_t GetSymbolForString( const char* name, bool create ) {
			return call_virtual< std::int32_t, const char*, bool >( this, symbol_for_string_slot, name, create );
		}

		// the name a symbol stands for; null when unknown.
		const char* GetStringForSymbol( std::int32_t symbol ) {
			return call_virtual< const char*, std::int32_t >( this, string_for_symbol_slot, symbol );
		}

		// a name's case-sensitive symbol. its case-insensitive symbol is written to case_insensitive.
		std::int32_t GetSymbolForStringCaseSensitive( std::int32_t& case_insensitive, const char* name, bool create ) {
			return call_virtual< std::int32_t, std::int32_t&, const char*, bool >( this, symbol_for_string_case_slot,
			                                                                       case_insensitive, name, create );
		}
	};

}

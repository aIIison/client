#pragma once

#include <cstdint>

namespace p2sr::sdk {

	// no such name in the game's symbol table.
	inline constexpr std::int32_t INVALID_KEY_SYMBOL{ -1 };

	// one node, as Portal 2 lays it out (the public SDK's KeyValues fields).
	struct KeyValues {
		// a value's type in m_iDataType.
		enum types_t : std::uint8_t {
			TYPE_NONE    = 0,  // a node with children
			TYPE_STRING  = 1,
			TYPE_INT     = 2,
			TYPE_FLOAT   = 3,
			TYPE_PTR     = 4,
			TYPE_WSTRING = 5,
			TYPE_UINT64  = 7,  // m_sValue points to the 8 bytes
		};

		// the name's case-insensitive symbol in these bits, and the low byte of its case-sensitive one above them. the
		// mask's name is ours.
		static constexpr std::uint32_t symbol_mask{ 0x00ffffff };

		std::uint32_t m_key;
		char*         m_sValue;
		void*         m_wsValue;
		std::int32_t  m_iValue;  // int, float bits or pointer
		std::uint8_t  m_iDataType;
		std::uint8_t  m_bHasEscapeSequences;
		std::uint16_t m_iKeyNameCaseSensitive2;  // the case-sensitive symbol's upper 16 bits
		KeyValues*    m_pPeer;
		KeyValues*    m_pSub;
		KeyValues*    m_pChain;
		void*         m_pExpressionGetSymbolProc;
	};

	static_assert( sizeof( KeyValues ) == 36, "Portal 2 KeyValues layout changed" );

}

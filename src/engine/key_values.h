#pragma once

#include <cstddef>
#include <cstdint>

// KeyValues, the tree of named values the game's match sessions and their events are made of (docs/re/coop_lobby.md,
// "KeyValues").
//
// the client reads the game's trees in place and never frees one. it builds its own in its own memory for the calls that
// only read or copy them, and never hands one to a call that would free it.
namespace p2sr::sdk {

	// one node, as Portal 2 lays it out (the public SDK's KeyValues fields).
	struct KeyValues {
		// a value's type in m_iDataType.
		static constexpr std::uint8_t type_none{ 0 };  // a node with children
		static constexpr std::uint8_t type_string{ 1 };
		static constexpr std::uint8_t type_int{ 2 };
		static constexpr std::uint8_t type_float{ 3 };
		static constexpr std::uint8_t type_pointer{ 4 };
		static constexpr std::uint8_t type_wide_string{ 5 };
		static constexpr std::uint8_t type_uint64{ 7 };  // m_sValue points to the 8 bytes

		// low 24 bits: the name's case-insensitive symbol. high 8 bits: the low byte of its case-sensitive symbol.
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

	// the game's symbol table (IKeyValuesSystem), or a test's: names to symbols and back.
	struct key_symbols_t {
		static constexpr std::int32_t invalid_symbol{ -1 };  // no such name

		// a name's case-insensitive symbol, and its case-sensitive one in case_sensitive. create adds a name that isn't
		// there yet.
		std::int32_t ( *m_symbol )( void* context, const char* name, bool create, std::int32_t& case_sensitive );

		// the name a case-sensitive symbol stands for; null when unknown.
		const char* ( *m_name )( void* context, std::int32_t case_sensitive );

		void* m_context;
	};

	// a node's name; "" when unknown.
	const char* key_name( const key_symbols_t& symbols, const KeyValues* node ) noexcept;

	// the node at a '/' separated path below node, or node itself for "". names match without case, as
	// KeyValues::FindKey does it. null when missing.
	const KeyValues* find_key( const key_symbols_t& symbols, const KeyValues* node, const char* path ) noexcept;

	// a value, or fallback when it is missing: text only from a string node, numbers from number nodes or parsed from a
	// string one. the node stays as it is; KeyValues' own getters turn numbers into strings in place.
	const char*   key_text( const key_symbols_t& symbols, const KeyValues* node, const char* path,
	                        const char* fallback = "" ) noexcept;
	std::int32_t  key_integer( const key_symbols_t& symbols, const KeyValues* node, const char* path,
	                           std::int32_t fallback = 0 ) noexcept;
	std::uint64_t key_uint64( const key_symbols_t& symbols, const KeyValues* node, const char* path,
	                          std::uint64_t fallback = 0 ) noexcept;

	// a tree the client owns, built from KeyValues text ("system { network LIVE } options { action create }"). it is what
	// KeyValues::FromString would make, every value a string, but in fixed storage that goes with the builder. it is only
	// passed to calls that read or copy it (docs/re/coop_lobby.md).
	class KeyValuesBuilder {
	public:
		static constexpr std::size_t max_nodes{ 32 };
		static constexpr std::size_t max_text{ 512 };
		static constexpr std::size_t max_depth{ 8 };

		// null when the text doesn't parse, doesn't fit, or a name has no symbol.
		KeyValues* build( const key_symbols_t& symbols, const char* root, const char* text ) noexcept;

	private:
		KeyValues* node( const key_symbols_t& symbols, const char* name, std::size_t length ) noexcept;
		char*      keep( const char* text, std::size_t length ) noexcept;

		KeyValues   m_nodes[ max_nodes ]{ };
		char        m_text[ max_text ]{ };
		std::size_t m_node_count{ };
		std::size_t m_text_used{ };
	};

}

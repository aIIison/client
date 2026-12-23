#pragma once

#include <cstddef>
#include <cstdint>

// KeyValues, the tree of named values the game's match sessions and their
// events are made of (docs/re/coop_lobby.md, "KeyValues"). The client reads
// the game's trees in place and builds its own in its own memory for the
// calls that only read or copy them; it never hands a tree it built to a
// call that would free it, and never frees one of the game's.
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

		// low 24 bits: the name's case-insensitive symbol; high 8 bits: the
		// low byte of its case-sensitive symbol.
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

	// the game's symbol table (IKeyValuesSystem), or a test's: names to
	// symbols and back. invalid_symbol is "no such name".
	struct key_symbols_t {
		static constexpr std::int32_t invalid_symbol{ -1 };

		// a name's case-insensitive symbol, and its case-sensitive one in
		// case_sensitive; create adds a name that isn't there yet.
		std::int32_t ( *m_symbol )( void* context, const char* name, bool create, std::int32_t& case_sensitive );

		// the name a case-sensitive symbol stands for; null when unknown.
		const char* ( *m_name )( void* context, std::int32_t case_sensitive );
		void* m_context;
	};

	// a node's name; "" when unknown.
	const char* key_name( const key_symbols_t& symbols, const KeyValues* node ) noexcept;

	// the node at a '/' separated path below node (node itself for ""), as
	// KeyValues::FindKey matches names: without case. null when missing.
	const KeyValues* find_key( const key_symbols_t& symbols, const KeyValues* node, const char* path ) noexcept;

	// a value read without changing the node (KeyValues' own getters turn
	// numbers into strings in place): text only from a string node, numbers
	// from number nodes or parsed from a string one. fallback when missing.
	const char*   key_text( const key_symbols_t& symbols, const KeyValues* node, const char* path,
	                        const char* fallback = "" ) noexcept;
	std::int32_t  key_integer( const key_symbols_t& symbols, const KeyValues* node, const char* path,
	                           std::int32_t fallback = 0 ) noexcept;
	std::uint64_t key_uint64( const key_symbols_t& symbols, const KeyValues* node, const char* path,
	                          std::uint64_t fallback = 0 ) noexcept;

	// a tree the client owns, built from KeyValues text ("system { network
	// LIVE } options { action create }"), every value a string: what
	// KeyValues::FromString would make, in fixed storage. it is only passed
	// to calls that read or copy it (docs/re/coop_lobby.md), and freed with
	// the builder.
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

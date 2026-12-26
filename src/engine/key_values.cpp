#include "key_values.h"

#include <cstdlib>
#include <cstring>

namespace p2sr::sdk {
	namespace {
		constexpr std::uint32_t symbol_mask{ 0x00ffffff };

		// one token of KeyValues text: a brace, a quoted string or a bare word.
		struct token_t {
			const char* m_text;
			std::size_t m_length;
			bool        m_brace;  // { or }
		};

		bool blank( char character ) noexcept {
			return character == ' ' || character == '\t' || character == '\r' || character == '\n';
		}

		// the character ends a bare word.
		bool ends_word( char character ) noexcept {
			return !character || blank( character ) || character == '{' || character == '}' || character == '"';
		}

		// the next token from cursor on, which moves past it. false at the end of the text.
		bool next_token( const char*& cursor, token_t& token ) noexcept {
			while( blank( *cursor ) )
				++cursor;

			if( !*cursor )
				return false;

			if( *cursor == '{' || *cursor == '}' ) {
				token = { cursor++, 1, true };
				return true;
			}

			// a quoted string: up to the closing quote, or the text's end when there is none.
			if( *cursor == '"' ) {
				const char* start = ++cursor;
				while( *cursor && *cursor != '"' )
					++cursor;

				token = { start, static_cast< std::size_t >( cursor - start ), false };

				if( *cursor )
					++cursor;

				return true;
			}

			// a bare word.
			const char* start = cursor;
			while( !ends_word( *cursor ) )
				++cursor;

			token = { start, static_cast< std::size_t >( cursor - start ), false };
			return true;
		}

		// a path segment's case-insensitive symbol, without adding the name.
		std::int32_t find_symbol( const key_symbols_t& symbols, const char* name, std::size_t length ) noexcept {
			char segment[ 64 ];
			if( !symbols.m_symbol || length == 0 || length >= sizeof( segment ) )
				return INVALID_KEY_SYMBOL;

			std::memcpy( segment, name, length );
			segment[ length ] = '\0';

			std::int32_t case_sensitive{ };
			return symbols.m_symbol( symbols.m_context, segment, false, case_sensitive );
		}

		// makes child the last of parent's children.
		void append( KeyValues* parent, KeyValues* child ) noexcept {
			KeyValues** link = &parent->m_pSub;
			while( *link )
				link = &( *link )->m_pPeer;

			*link = child;
		}

		// whether node's name has this symbol, case aside.
		bool named( const KeyValues* node, std::int32_t symbol ) noexcept {
			return ( node->m_key & symbol_mask ) == ( static_cast< std::uint32_t >( symbol ) & symbol_mask );
		}
	}

	const char* key_name( const key_symbols_t& symbols, const KeyValues* node ) noexcept {
		if( !node || !symbols.m_name )
			return "";

		// the case-sensitive symbol's low byte is in the key, the rest in its own field.
		const std::uint32_t low   = node->m_key >> 24;
		const std::uint32_t upper = static_cast< std::uint32_t >( node->m_iKeyNameCaseSensitive2 ) << 8;
		const char*         name  = symbols.m_name( symbols.m_context, static_cast< std::int32_t >( low | upper ) );

		return name ? name : "";
	}

	const KeyValues* find_key( const key_symbols_t& symbols, const KeyValues* node, const char* path ) noexcept {
		if( !node || !path )
			return nullptr;

		while( node && *path ) {
			// the path's next name.
			const char* end = std::strchr( path, '/' );
			if( !end )
				end = path + std::strlen( path );

			const std::int32_t symbol = find_symbol( symbols, path, static_cast< std::size_t >( end - path ) );
			if( symbol == INVALID_KEY_SYMBOL )
				return nullptr;

			// the child of that name is where the rest of the path goes on.
			const KeyValues* child = node->m_pSub;
			while( child && !named( child, symbol ) )
				child = child->m_pPeer;

			node = child;
			path = *end ? end + 1 : end;
		}

		return node;
	}

	const char* key_text( const key_symbols_t& symbols, const KeyValues* node, const char* path,
	                      const char* fallback ) noexcept {
		const KeyValues* key = find_key( symbols, node, path );
		if( !key || key->m_iDataType != KeyValues::TYPE_STRING )
			return fallback;

		return key->m_sValue ? key->m_sValue : fallback;
	}

	std::int32_t key_integer( const key_symbols_t& symbols, const KeyValues* node, const char* path,
	                          std::int32_t fallback ) noexcept {
		const KeyValues* key = find_key( symbols, node, path );
		if( !key )
			return fallback;

		switch( key->m_iDataType ) {
		case KeyValues::TYPE_INT:
			return key->m_iValue;
		// a float's bits are in the integer's place.
		case KeyValues::TYPE_FLOAT: {
			float value{ };
			std::memcpy( &value, &key->m_iValue, sizeof( value ) );

			return static_cast< std::int32_t >( value );
		}
		case KeyValues::TYPE_UINT64:
			return static_cast< std::int32_t >(
			    key_uint64( symbols, key, "", static_cast< std::uint64_t >( fallback ) ) );
		case KeyValues::TYPE_STRING:
			return key->m_sValue ? static_cast< std::int32_t >( std::strtol( key->m_sValue, nullptr, 10 ) ) : fallback;
		default:
			return fallback;
		}
	}

	std::uint64_t key_uint64( const key_symbols_t& symbols, const KeyValues* node, const char* path,
	                          std::uint64_t fallback ) noexcept {
		const KeyValues* key = find_key( symbols, node, path );
		if( !key )
			return fallback;

		switch( key->m_iDataType ) {
		// eight bytes behind the string's pointer.
		case KeyValues::TYPE_UINT64: {
			if( !key->m_sValue )
				return fallback;

			std::uint64_t value{ };
			std::memcpy( &value, key->m_sValue, sizeof( value ) );

			return value;
		}
		case KeyValues::TYPE_INT:
			return static_cast< std::uint64_t >( static_cast< std::uint32_t >( key->m_iValue ) );
		case KeyValues::TYPE_STRING:
			return key->m_sValue ? std::strtoull( key->m_sValue, nullptr, 10 ) : fallback;
		default:
			return fallback;
		}
	}

	// 0 when it is missing.
	float key_float( const key_symbols_t& symbols, const KeyValues* node, const char* path ) noexcept {
		const KeyValues* key = find_key( symbols, node, path );

		if( key && key->m_iDataType == KeyValues::TYPE_FLOAT ) {
			float value{ };
			std::memcpy( &value, &key->m_iValue, sizeof( value ) );

			return value;
		}

		if( key && key->m_iDataType == KeyValues::TYPE_STRING && key->m_sValue )
			return std::strtof( key->m_sValue, nullptr );

		return static_cast< float >( key_integer( symbols, node, path ) );
	}

	char* KeyValuesBuilder::keep( const char* text, std::size_t length ) noexcept {
		if( m_text_used + length + 1 > max_text )
			return nullptr;

		char* kept = m_text + m_text_used;
		std::memcpy( kept, text, length );
		kept[ length ] = '\0';
		m_text_used += length + 1;

		return kept;
	}

	KeyValues* KeyValuesBuilder::node( const key_symbols_t& symbols, const char* name, std::size_t length ) noexcept {
		const char* kept = keep( name, length );
		if( !kept || m_node_count >= max_nodes || !symbols.m_symbol )
			return nullptr;

		// both symbols, as the KeyValues constructor stores them.
		std::int32_t       case_sensitive{ };
		const std::int32_t symbol = symbols.m_symbol( symbols.m_context, kept, true, case_sensitive );
		if( symbol == INVALID_KEY_SYMBOL || case_sensitive == INVALID_KEY_SYMBOL )
			return nullptr;

		const std::uint32_t any_case = static_cast< std::uint32_t >( symbol ) & symbol_mask;
		const auto          cased    = static_cast< std::uint32_t >( case_sensitive );

		KeyValues& created               = m_nodes[ m_node_count++ ];
		created                          = { };
		created.m_key                    = any_case | ( ( cased & 0xff ) << 24 );
		created.m_iKeyNameCaseSensitive2 = static_cast< std::uint16_t >( cased >> 8 );

		return &created;
	}

	KeyValues* KeyValuesBuilder::build( const key_symbols_t& symbols, const char* root, const char* text ) noexcept {
		m_node_count = 0;
		m_text_used  = 0;

		if( !root || !text )
			return nullptr;

		KeyValues* tree = node( symbols, root, std::strlen( root ) );
		if( !tree )
			return nullptr;

		// the open blocks, innermost last.
		KeyValues*  open[ max_depth ]{ tree };
		std::size_t depth  = 0;
		const char* cursor = text;
		token_t     token{ };

		while( next_token( cursor, token ) ) {
			if( token.m_brace ) {
				// a block only closes; it opens after its name.
				if( token.m_text[ 0 ] != '}' || depth == 0 )
					return nullptr;

				--depth;
				continue;
			}

			// a name, then its value or the block it opens.
			KeyValues* key = node( symbols, token.m_text, token.m_length );
			token_t    value{ };
			if( !key || !next_token( cursor, value ) )
				return nullptr;

			append( open[ depth ], key );

			if( value.m_brace ) {
				if( value.m_text[ 0 ] != '{' || depth + 1 >= max_depth )
					return nullptr;

				open[ ++depth ] = key;
				continue;
			}

			key->m_iDataType = KeyValues::TYPE_STRING;
			key->m_sValue    = keep( value.m_text, value.m_length );
			if( !key->m_sValue )
				return nullptr;
		}

		// every block has to be closed again.
		return depth == 0 ? tree : nullptr;
	}

}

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

		bool next_token( const char*& cursor, token_t& token ) noexcept {
			while( *cursor == ' ' || *cursor == '\t' || *cursor == '\r' || *cursor == '\n' )
				++cursor;

			if( !*cursor )
				return false;

			if( *cursor == '{' || *cursor == '}' ) {
				token = { cursor++, 1, true };
				return true;
			}

			if( *cursor == '"' ) {
				const char* start = ++cursor;
				while( *cursor && *cursor != '"' )
					++cursor;

				token = { start, static_cast< std::size_t >( cursor - start ), false };

				if( *cursor )
					++cursor;

				return true;
			}

			const char* start = cursor;
			while( *cursor && *cursor != ' ' && *cursor != '\t' && *cursor != '\r' && *cursor != '\n' &&
			       *cursor != '{' && *cursor != '}' && *cursor != '"' )
				++cursor;

			token = { start, static_cast< std::size_t >( cursor - start ), false };
			return true;
		}

		// a path segment's case-insensitive symbol, without adding the name.
		std::int32_t find_symbol( const key_symbols_t& symbols, const char* name, std::size_t length ) noexcept {
			char segment[ 64 ];

			if( !symbols.m_symbol || length == 0 || length >= sizeof( segment ) )
				return key_symbols_t::invalid_symbol;

			std::memcpy( segment, name, length );
			segment[ length ] = '\0';
			std::int32_t case_sensitive{ };

			return symbols.m_symbol( symbols.m_context, segment, false, case_sensitive );
		}

		void append( key_values_t* parent, key_values_t* child ) noexcept {
			key_values_t** link = &parent->m_sub;
			while( *link )
				link = &( *link )->m_peer;

			*link = child;
		}
	}

	const char* key_name( const key_symbols_t& symbols, const key_values_t* node ) noexcept {
		if( !node || !symbols.m_name )
			return "";

		const std::int32_t case_sensitive = static_cast< std::int32_t >(
		    ( node->m_key >> 24 ) | ( static_cast< std::uint32_t >( node->m_key_case_high ) << 8 ) );
		const char* name = symbols.m_name( symbols.m_context, case_sensitive );

		return name ? name : "";
	}

	const key_values_t* find_key( const key_symbols_t& symbols, const key_values_t* node, const char* path ) noexcept {
		if( !node || !path )
			return nullptr;

		while( node && *path ) {
			const char* end = std::strchr( path, '/' );
			if( !end )
				end = path + std::strlen( path );

			const std::int32_t symbol = find_symbol( symbols, path, static_cast< std::size_t >( end - path ) );
			if( symbol == key_symbols_t::invalid_symbol )
				return nullptr;

			const key_values_t* child = node->m_sub;
			while( child && ( child->m_key & symbol_mask ) != ( static_cast< std::uint32_t >( symbol ) & symbol_mask ) )
				child = child->m_peer;

			node = child;
			path = *end ? end + 1 : end;
		}

		return node;
	}

	const char* key_text( const key_symbols_t& symbols, const key_values_t* node, const char* path,
	                      const char* fallback ) noexcept {
		const key_values_t* key = find_key( symbols, node, path );
		return key && key->m_type == key_values_t::type_string && key->m_string ? key->m_string : fallback;
	}

	std::int32_t key_integer( const key_symbols_t& symbols, const key_values_t* node, const char* path,
	                          std::int32_t fallback ) noexcept {
		const key_values_t* key = find_key( symbols, node, path );
		if( !key )
			return fallback;

		switch( key->m_type ) {
		case key_values_t::type_int:
			return key->m_value;
		case key_values_t::type_float: {
			float value{ };
			std::memcpy( &value, &key->m_value, sizeof( value ) );

			return static_cast< std::int32_t >( value );
		}
		case key_values_t::type_uint64:
			return static_cast< std::int32_t >(
			    key_uint64( symbols, key, "", static_cast< std::uint64_t >( fallback ) ) );
		case key_values_t::type_string:
			return key->m_string ? static_cast< std::int32_t >( std::strtol( key->m_string, nullptr, 10 ) ) : fallback;
		default:
			return fallback;
		}
	}

	std::uint64_t key_uint64( const key_symbols_t& symbols, const key_values_t* node, const char* path,
	                          std::uint64_t fallback ) noexcept {
		const key_values_t* key = find_key( symbols, node, path );
		if( !key )
			return fallback;

		switch( key->m_type ) {
		case key_values_t::type_uint64: {
			if( !key->m_string )
				return fallback;

			std::uint64_t value{ };
			std::memcpy( &value, key->m_string, sizeof( value ) );

			return value;
		}
		case key_values_t::type_int:
			return static_cast< std::uint64_t >( static_cast< std::uint32_t >( key->m_value ) );
		case key_values_t::type_string:
			return key->m_string ? std::strtoull( key->m_string, nullptr, 10 ) : fallback;
		default:
			return fallback;
		}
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

	key_values_t* KeyValuesBuilder::node( const key_symbols_t& symbols, const char* name,
	                                      std::size_t length ) noexcept {
		const char* kept = keep( name, length );
		if( !kept || m_node_count >= max_nodes || !symbols.m_symbol )
			return nullptr;

		// both symbols, as the KeyValues constructor stores them.
		std::int32_t       case_sensitive{ };
		const std::int32_t symbol = symbols.m_symbol( symbols.m_context, kept, true, case_sensitive );
		if( symbol == key_symbols_t::invalid_symbol || case_sensitive == key_symbols_t::invalid_symbol )
			return nullptr;

		key_values_t& created   = m_nodes[ m_node_count++ ];
		created                 = { };
		const auto upper        = static_cast< std::uint32_t >( case_sensitive );
		created.m_key           = ( static_cast< std::uint32_t >( symbol ) & symbol_mask ) | ( ( upper & 0xff ) << 24 );
		created.m_key_case_high = static_cast< std::uint16_t >( upper >> 8 );

		return &created;
	}

	key_values_t* KeyValuesBuilder::build( const key_symbols_t& symbols, const char* root, const char* text ) noexcept {
		m_node_count = 0;
		m_text_used  = 0;

		if( !root || !text )
			return nullptr;

		key_values_t* tree = node( symbols, root, std::strlen( root ) );
		if( !tree )
			return nullptr;

		// the open blocks, innermost last.
		key_values_t* open[ max_depth ]{ tree };
		std::size_t   depth  = 0;
		const char*   cursor = text;
		token_t       token{ };
		while( next_token( cursor, token ) ) {
			if( token.m_brace ) {
				// a block only closes; it opens after its name.
				if( token.m_text[ 0 ] != '}' || depth == 0 )
					return nullptr;

				--depth;
				continue;
			}

			key_values_t* key = node( symbols, token.m_text, token.m_length );
			token_t       value{ };
			if( !key || !next_token( cursor, value ) )
				return nullptr;

			append( open[ depth ], key );

			if( value.m_brace ) {
				if( value.m_text[ 0 ] != '{' || depth + 1 >= max_depth )
					return nullptr;

				open[ ++depth ] = key;
				continue;
			}

			key->m_string = keep( value.m_text, value.m_length );
			key->m_type   = key_values_t::type_string;

			if( !key->m_string )
				return nullptr;
		}

		return depth == 0 ? tree : nullptr;
	}

}

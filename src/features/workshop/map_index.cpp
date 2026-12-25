#include "map_index.h"

#include "json.h"

#include <cstdlib>

namespace p2sr::workshop {
	namespace {
		// Steam's numbers don't fit in JSON's, so they are kept as text.
		std::uint64_t read_number( const json::value_t& entry, const char* key ) {
			return std::strtoull( json::text( entry, key ).c_str( ), nullptr, 10 );
		}
	}

	std::string write_index( const index_t& index ) {
		json::writer_t writer;
		writer.begin_object( );
		writer.key( "maps" );
		writer.begin_object( );

		for( const auto& [ number, entry ] : index ) {
			writer.key( std::to_string( number ) );
			writer.begin_object( );
			writer.member( "item", std::to_string( entry.m_item ) );
			writer.member( "name", entry.m_name );
			writer.member( "author_id", std::to_string( entry.m_author_id ) );
			writer.member( "author", entry.m_author );
			writer.member( "picture", entry.m_picture );
			writer.member( "coop", entry.m_coop );
			writer.end_object( );
		}

		writer.end_object( );
		writer.end_object( );

		return writer.str( );
	}

	index_t read_index( const std::string& text ) {
		index_t       index;
		json::value_t document;

		if( !json::parse( text.data( ), text.size( ), document ) )
			return index;

		const json::value_t* const maps = json::member( document, "maps" );
		if( !maps || maps->m_type != json::type_t::object )
			return index;

		for( std::size_t at = 0; at < maps->m_items.size( ); ++at ) {
			const json::value_t& entry  = maps->m_items[ at ];
			const std::uint64_t  number = std::strtoull( maps->m_keys[ at ].c_str( ), nullptr, 10 );

			if( number == 0 )
				continue;

			index_entry_t& known = index[ number ];
			known.m_item         = read_number( entry, "item" );
			known.m_name         = json::text( entry, "name" );
			known.m_author_id    = read_number( entry, "author_id" );
			known.m_author       = json::text( entry, "author" );
			known.m_picture      = json::text( entry, "picture" );
			known.m_coop         = json::boolean( entry, "coop" );
		}

		return index;
	}
}

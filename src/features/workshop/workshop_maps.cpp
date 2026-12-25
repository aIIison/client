#include "workshop_maps.h"

#include "text.h"

#include <algorithm>
#include <unordered_set>
#include <utility>

namespace p2sr::workshop {
	std::int32_t download_percent( const download_t& download ) noexcept {
		if( download.m_total <= 0 )
			return 0;

		const std::int64_t received = std::clamp< std::int64_t >( download.m_received, 0, download.m_total );

		return static_cast< std::int32_t >( received * 100 / download.m_total );
	}

	// -- texts from strangers --

	namespace {
		// what stands in place of a broken byte.
		constexpr std::uint32_t broken_character{ 0xFFFD };

		// line breaks, tabs and the rest of the control characters.
		bool control_character( std::uint32_t character ) noexcept {
			const bool ascii  = character < 0x20 || character == 0x7F;
			const bool latin  = character >= 0x80 && character <= 0x9F;
			const bool breaks = character == 0x2028 || character == 0x2029;

			return ascii || latin || breaks;
		}

		// unseen: no width, or it turns the direction of the text after it.
		bool unseen_character( std::uint32_t character ) noexcept {
			const bool marks    = character >= 0x200B && character <= 0x200F;
			const bool turns    = character >= 0x202A && character <= 0x202E;
			const bool isolates = character >= 0x2060 && character <= 0x206F;

			return marks || turns || isolates || character == 0x061C || character == 0xFEFF;
		}
	}

	std::string clean_line( const std::string& text, const char* instead ) {
		std::string line;
		const auto* at = reinterpret_cast< const unsigned char* >( text.c_str( ) );

		while( *at ) {
			const unsigned char* const start     = at;
			const std::uint32_t        character = next_character( at );

			if( unseen_character( character ) )
				continue;

			if( control_character( character ) )
				line += ' ';
			else if( character == broken_character )
				line += "\xEF\xBF\xBD";
			else
				line.append( reinterpret_cast< const char* >( start ), static_cast< std::size_t >( at - start ) );
		}

		line = trim( line );

		return line.empty( ) ? instead : line;
	}

	// -- the lists --

	void add_maps( std::vector< map_t >& maps, std::vector< map_t > page ) {
		std::unordered_set< std::uint64_t > known;

		for( const map_t& map : maps )
			known.insert( map.m_id );

		for( map_t& map : page ) {
			if( !known.insert( map.m_id ).second )
				continue;

			map.m_name   = clean_line( map.m_name, "Unnamed map" );
			map.m_author = clean_line( map.m_author, "Unknown author" );
			maps.push_back( std::move( map ) );
		}
	}

	void find_maps( const std::vector< map_t >& maps, const char* search, std::vector< std::size_t >& found ) {
		found.clear( );

		for( std::size_t index = 0; index < maps.size( ); ++index ) {
			const map_t& map   = maps[ index ];
			const bool   named = contains_without_case( map.m_name.c_str( ), search ) ||
			                   contains_without_case( map.m_author.c_str( ), search );

			if( named || std::to_string( map.m_id ) == search )
				found.push_back( index );
		}
	}
}

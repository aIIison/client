#include "workshop_maps.h"

#include "stranger_text.h"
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

	// -- the lists --

	void add_maps( std::vector< map_t >& maps, std::vector< map_t > page ) {
		std::unordered_set< std::uint64_t > known;

		for( const map_t& map : maps )
			known.insert( map.m_id );

		for( map_t& map : page ) {
			if( !known.insert( map.m_id ).second )
				continue;

			map.m_name   = clean_line( map.m_name, "Unnamed map" );
			map.m_author = clean_line( map.m_author, "" );
			maps.push_back( std::move( map ) );
		}
	}

	void find_maps( const std::vector< map_t >& maps, const char* search, players_t players,
	                std::vector< std::size_t >& found ) {
		found.clear( );

		for( std::size_t index = 0; index < maps.size( ); ++index ) {
			const map_t& map = maps[ index ];

			if( players != players_t::any && map.m_coop != ( players == players_t::two ) )
				continue;

			const bool named = contains_without_case( map.m_name.c_str( ), search ) ||
			                   contains_without_case( map.m_author.c_str( ), search );

			if( named || std::to_string( map.m_id ) == search )
				found.push_back( index );
		}
	}
}

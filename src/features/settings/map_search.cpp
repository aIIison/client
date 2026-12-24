// the map search of a place: every official map by name, file or chapter, and the others the place names.
#include "map_search.h"

#include "game_maps.h"
#include "row_places.h"
#include "text.h"

#include <algorithm>

namespace p2sr::settings {
	namespace {
		// the maps a text names before it counts the rest.
		constexpr std::size_t named_maps{ 3 };

		// room for the maps a place names that aren't official.
		constexpr std::size_t other_maps{ 16 };

		const ui_field_t map_fields[]{
		    { "index", ui_value_t::integer, offsetof( place_map_t, m_index ), 0 },
		    { "checked", ui_value_t::toggle, offsetof( place_map_t, m_checked ), 0 },
		    { "name", ui_value_t::text, offsetof( place_map_t, m_name ), sizeof( place_map_t::m_name ) },
		    { "where", ui_value_t::text, offsetof( place_map_t, m_where ), sizeof( place_map_t::m_where ) },
		};

		// "Chapter 1: The Courtesy Call", "Course 1: Team Building", as the Full game screen names them, so
		// the search finds a chapter's maps.
		std::string chapter_of( const cm_map_t& map ) {
			const bool coop = map.m_mode == cm_mode_t::coop;
			for( const cm_chapter_t& chapter : cm_chapters ) {
				if( chapter.m_mode != map.m_mode || chapter.m_number != map.m_chapter )
					continue;

				const std::string number = std::to_string( chapter.m_number );
				return ( coop ? "Course " : "Chapter " ) + number + ": " + chapter.m_name;
			}

			return coop ? "Coop" : "Single player";
		}

		bool official( const std::string& file ) noexcept {
			const cm_map_t* maps = game_maps( );
			for( std::size_t index = 0; index < game_map_count; ++index ) {
				if( equal_without_case( file, maps[ index ].m_file ) )
					return true;
			}

			return false;
		}

		bool names_map( const std::vector< std::string >& maps, const std::string& file ) noexcept {
			const auto same_file = [ &file ]( const std::string& map ) {
				return equal_without_case( map, file.c_str( ) );
			};
			return std::any_of( maps.begin( ), maps.end( ), same_file );
		}
	}

	MapSearch::MapSearch( ) {
		m_rows.assign( game_map_count + other_maps, place_map_t{ } );
	}

	void MapSearch::bind( model_binder_t& bind, const char* name ) {
		bind.list( name, map_fields, m_rows.data( ), m_count );
	}

	void MapSearch::clear( ) noexcept {
		m_count = 0;
	}

	void MapSearch::find( const std::vector< std::string >& named, const char* query ) {
		m_count = 0;
		m_maps.clear( );

		// the official maps, then the ones the place names that aren't.
		const cm_map_t* maps = game_maps( );

		for( std::size_t index = 0; index < game_map_count; ++index )
			m_maps.push_back( { maps[ index ].m_file, maps[ index ].m_name, chapter_of( maps[ index ] ) } );

		for( const std::string& file : named ) {
			if( !official( file ) )
				m_maps.push_back( { file, file, "Not an official map" } );
		}

		// the ones the search finds.
		for( std::size_t index = 0; index < m_maps.size( ) && m_count < m_rows.size( ); ++index ) {
			const map_t& map   = m_maps[ index ];
			const bool   found = contains_without_case( map.m_name.c_str( ), query ) ||
			                   contains_without_case( map.m_file.c_str( ), query ) ||
			                   contains_without_case( map.m_where.c_str( ), query );
			if( !found )
				continue;

			place_map_t& row = m_rows[ m_count++ ];
			row              = { };
			row.m_index      = static_cast< std::int32_t >( index );
			row.m_checked    = names_map( named, map.m_file );
			copy_text( row.m_name, map.m_name );
			copy_text( row.m_where, map.m_where );
		}
	}

	bool MapSearch::toggle( std::vector< std::string >& named, std::size_t index ) const {
		if( index >= m_maps.size( ) )
			return false;

		const std::string& file = m_maps[ index ].m_file;
		const auto         same = [ &file ]( const std::string& map ) { return equal_without_case( map, file.c_str( ) ); };
		const auto         at   = std::find_if( named.begin( ), named.end( ), same );

		if( at != named.end( ) )
			named.erase( at );
		else
			named.push_back( file );

		return true;
	}

	std::string maps_text( const std::vector< std::string >& maps ) {
		if( maps.empty( ) )
			return "Any map";

		std::string text;
		for( std::size_t index = 0; index < maps.size( ) && index < named_maps; ++index )
			text += ( index ? ", " : "" ) + map_label( maps[ index ] );

		if( maps.size( ) > named_maps )
			text += " and " + std::to_string( maps.size( ) - named_maps ) + " more";

		return text;
	}
}

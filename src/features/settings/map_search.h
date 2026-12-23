#pragma once

#include "ui_bind.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// the maps a place can name, as a search lists them: the official ones, and those it names already. a row's values by
// place (place_editor.h) and a key's job (game_options/key_map_screen.h) use it. game thread.
namespace p2sr::settings {
	// one map as RML binds it.
	struct place_map_t {
		std::int32_t m_index;  // into the map list
		bool         m_checked;
		char         m_name[ 48 ];
		char         m_where[ 64 ];  // "Chapter 1: The Courtesy Call", or "Not an official map"
	};

	class MapSearch {
	public:
		MapSearch( );

		void bind( model_binder_t& bind, const char* name );

		// lists the maps a search finds by name, file or chapter, those a place names checked.
		void find( const std::vector< std::string >& named, const char* query );
		void clear( ) noexcept;

		// a listed map into a place's maps, or out of them; false for no such map.
		bool toggle( std::vector< std::string >& named, std::size_t index ) const;

		const place_map_t* rows( ) const noexcept {
			return m_rows.data( );
		}

		std::size_t count( ) const noexcept {
			return m_count;
		}

	private:
		struct map_t {
			std::string m_file;
			std::string m_name;
			std::string m_where;
		};

		// every map, and the ones found: a fixed size, so the UI's pointer stays.
		std::vector< map_t >       m_maps;
		std::vector< place_map_t > m_rows;
		std::size_t                m_count{ };
	};

	// a place's maps for people, the first few by name: "Any map", "Laser Stairs, Dual Lasers and 2 more".
	std::string maps_text( const std::vector< std::string >& maps );
}

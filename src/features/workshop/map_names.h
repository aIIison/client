#pragma once

#include <cstddef>
#include <string>

namespace p2sr::workshop {
	// room for the longest name Steam gives.
	inline constexpr std::size_t max_shown_name{ 129 };

	// the names Steam gave the workshop maps and their authors, for the screens that say which map it is. LocalMaps has them.
	struct map_names_t {
		// empty for a map without one; null: no map has one.
		std::string ( *m_find )( void* context, const char* map ){ };
		void* m_context{ };

		// who made it, asked the same way.
		std::string ( *m_find_author )( void* context, const char* map ){ };

		std::string find( const char* map ) const;
		std::string author( const char* map ) const;

		// what a screen calls any map: a workshop map by that name, else as demos::map_display_name has it.
		std::string shown( const char* map ) const;
	};
}

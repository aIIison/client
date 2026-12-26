#include "map_names.h"

#include "demos/demo_rows.h"

namespace p2sr::workshop {
	std::string map_names_t::find( const char* map ) const {
		return m_find && map ? m_find( m_context, map ) : std::string{ };
	}

	std::string map_names_t::author( const char* map ) const {
		return m_find_author && map ? m_find_author( m_context, map ) : std::string{ };
	}

	std::string map_names_t::shown( const char* map ) const {
		const std::string name = find( map );

		return name.empty( ) ? demos::map_display_name( map ) : name;
	}
}

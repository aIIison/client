#include "cm_maps.h"

#include <cstring>

// looking up a challenge mode chamber or its chapter.

namespace p2sr {

	const cm_map_t* find_cm_map( const char* file ) noexcept {
		if( !file )
			return nullptr;

		for( const cm_map_t& map : cm_maps )
			if( std::strcmp( map.m_file, file ) == 0 )
				return &map;

		return nullptr;
	}

	const char* cm_chapter_name( cm_mode_t mode, std::uint8_t chapter ) noexcept {
		for( const cm_chapter_t& entry : cm_chapters )
			if( entry.m_mode == mode && entry.m_number == chapter )
				return entry.m_name;

		return nullptr;
	}

}

#include "cm_maps.h"

#include "store.h"

#include <cstring>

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

	bool chapter_pb_sum( const Store& store, cm_mode_t mode, std::uint8_t chapter, const char* category, chapter_sum_t& sum ) {
		sum = { 0, 0, 0 };
		if( !cm_chapter_name( mode, chapter ) || !category )
			return false;

		for( const cm_map_t& map : cm_maps ) {
			if( map.m_mode != mode || map.m_chapter != chapter )
				continue;

			++sum.m_chambers;
			chamber_stats_t stats{ };
			if( store.chamber( map.m_file, category, stats ) && stats.m_pb_ticks != no_time ) {
				sum.m_ticks += stats.m_pb_ticks;
				++sum.m_with_pb;
			}
		}

		return true;
	}

}

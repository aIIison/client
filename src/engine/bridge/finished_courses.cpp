#include "finished_courses.h"

#include "matchmaking/match_framework.h"

#include <cstring>

namespace p2sr {
	namespace {
		constexpr std::size_t course_count{ 6 };
		constexpr std::size_t maps_in_row{ 16 };

		// how many maps each course has, Art Therapy last.
		constexpr std::size_t course_maps[ course_count ]{ 6, 8, 8, 9, 8, 9 };

		// one map's place in the list.
		constexpr std::size_t place_of( std::size_t player, std::size_t course, std::size_t map ) noexcept {
			return ( player * course_count + course ) * maps_in_row + map;
		}

		// marks a player's first courses, but for the map each of them leaves out.
		void mark_courses( finished_maps_t& list, std::size_t player, std::size_t courses, std::size_t left_out ) noexcept {
			for( std::size_t course = 0; course < courses; ++course ) {
				for( std::size_t map = 0; map < course_maps[ course ]; ++map )
					list[ place_of( player, course, map ) ] = map == left_out ? 0 : 1;
			}
		}
	}

	finished_maps_t marked_maps( ) noexcept {
		finished_maps_t list{ };

		// no course has a map this far on, so nothing is left out.
		mark_courses( list, 0, course_count, maps_in_row );
		mark_courses( list, 1, course_count, maps_in_row );

		return list;
	}

	finished_maps_t finished_maps( std::int32_t count ) noexcept {
		finished_maps_t list{ };

		if( count < 0 || count > FinishedCourses::most )
			return list;

		// blue lacks each course's first map, orange its second.
		mark_courses( list, 0, static_cast< std::size_t >( count ), 0 );
		mark_courses( list, 1, static_cast< std::size_t >( count ), 1 );

		return list;
	}

	bool replace_marked( std::uint8_t* list, std::int32_t count ) noexcept {
		if( !list || count < 0 || count > FinishedCourses::most )
			return false;

		// another layout, an online game or a marking that isn't whole looks different.
		const finished_maps_t marked = marked_maps( );
		if( std::memcmp( list, marked.data( ), marked.size( ) ) != 0 )
			return false;

		// never through the game's own functions for this: they send the players' statistics, which are saved.
		const finished_maps_t finished = finished_maps( count );
		std::memcpy( list, finished.data( ), finished.size( ) );

		return true;
	}

	void FinishedCourses::use( std::int32_t list_offset, sdk::IMatchFramework* framework ) noexcept {
		m_list_offset = list_offset;
		m_framework   = framework;
		m_count       = off;
	}

	bool FinishedCourses::ready( ) const noexcept {
		return m_list_offset > 0 && m_framework != nullptr;
	}

	bool FinishedCourses::want( std::int32_t count ) noexcept {
		m_count = off;

		if( count == off )
			return true;

		if( !ready( ) || count < 0 || count > most )
			return false;

		m_count = count;
		return true;
	}

	bool FinishedCourses::hub( const char* map ) noexcept {
		return map && std::strcmp( map, "mp_coop_lobby_3" ) == 0;
	}

	const char* FinishedCourses::write( void* rules, const level_t& level ) const noexcept {
		if( const char* why = refusal( rules, level ) )
			return why;

		auto* list = static_cast< std::uint8_t* >( rules ) + m_list_offset;
		return replace_marked( list, m_count ) ? nullptr : "the game didn't mark every map as finished";
	}

	const char* FinishedCourses::refusal( const void* rules, const level_t& level ) const noexcept {
		if( !on( ) )
			return "it is off";

		if( !ready( ) || !rules )
			return "the list or the match sessions weren't found";

		if( !hub( level.m_map ) )
			return "this isn't the hub";

		if( !level.m_server || !level.m_splitscreen )
			return "this isn't split screen on a server of this game";

		// asked last, right before the write: without a session the matchmaking saves no statistic and no award, and the
		// hub asks for a taunt at the reveals of courses 2 and 3.
		if( m_framework->GetMatchSession( ) )
			return "there is a match session";

		return nullptr;
	}

}

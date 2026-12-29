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

	bool restore_marked( std::uint8_t* list, std::int32_t count ) noexcept {
		if( !list || count < 0 || count > FinishedCourses::most )
			return false;

		const finished_maps_t finished = finished_maps( count );
		if( std::memcmp( list, finished.data( ), finished.size( ) ) != 0 )
			return false;

		const finished_maps_t marked = marked_maps( );
		std::memcpy( list, marked.data( ), marked.size( ) );

		return true;
	}

	void FinishedCourses::use( void* const* game_rules, std::int32_t list_offset, sdk::IMatchFramework* framework ) noexcept {
		m_game_rules  = game_rules;
		m_list_offset = list_offset;
		m_framework   = framework;
		m_count       = off;
	}

	bool FinishedCourses::ready( ) const noexcept {
		return m_game_rules && m_list_offset > 0 && m_framework;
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

	bool FinishedCourses::in_hub( const level_t& level ) noexcept {
		return hub( level.m_map ) && level.m_server && level.m_splitscreen;
	}

	bool FinishedCourses::session( ) const noexcept {
		return m_framework && m_framework->GetMatchSession( );
	}

	const char* FinishedCourses::write( void* rules, const level_t& level ) noexcept {
		if( const char* why = refusal( rules, level ) )
			return why;

		auto* list = static_cast< std::uint8_t* >( rules ) + m_list_offset;
		if( !replace_marked( list, m_count ) )
			return "the game didn't mark every map as finished";

		m_written |= 1u << m_count;
		return nullptr;
	}

	bool FinishedCourses::put_back( const level_t& level ) const noexcept {
		// the rules are asked for anew each time: every level load makes new ones.
		void* const rules = ready( ) && in_hub( level ) ? *m_game_rules : nullptr;
		if( !rules )
			return false;

		// a savestate may have brought back the list of an earlier count.
		auto* list = static_cast< std::uint8_t* >( rules ) + m_list_offset;

		for( std::int32_t count = 0; count <= most; ++count ) {
			if( ( m_written >> count & 1 ) && restore_marked( list, count ) )
				return true;
		}

		return false;
	}

	const char* FinishedCourses::refusal( const void* rules, const level_t& level ) const noexcept {
		if( !on( ) )
			return "it is off";

		if( !ready( ) || !rules )
			return "the list or the match sessions weren't found";

		// put_back( ) has to find the same ones.
		if( *m_game_rules != rules )
			return "these aren't the server's game rules";

		if( !in_hub( level ) )
			return "this isn't the hub in split screen on a server of this game";

		// asked last, right before the write: without a session the matchmaking saves no statistic and no award, and the
		// hub asks for a taunt at the reveals of courses 2 and 3.
		if( session( ) )
			return "there is a match session";

		return nullptr;
	}

}

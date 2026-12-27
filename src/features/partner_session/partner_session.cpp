#include "partner_session.h"

#include "cm_maps.h"
#include "game_maps.h"

namespace p2sr::partner_session {
	namespace {
		// Art Therapy isn't part of the run.
		constexpr std::uint8_t last_course{ 5 };

		const char* course_name( std::uint8_t course ) noexcept {
			for( const cm_chapter_t& chapter : cm_chapters ) {
				if( chapter.m_mode == cm_mode_t::coop && chapter.m_number == course )
					return chapter.m_name;
			}

			return nullptr;
		}

		std::vector< start_point_t > list_start_points( ) {
			std::vector< start_point_t > points;

			const transition_map_t* const first = find_transition_map( "mp_coop_start" );
			if( first )
				points.push_back( { first->m_file, first->m_name, 0, nullptr, false } );

			std::uint8_t course{ };
			for( const cm_map_t& map : cm_maps ) {
				if( map.m_mode != cm_mode_t::coop || map.m_chapter > last_course )
					continue;

				const bool first_level = map.m_chapter != course;
				points.push_back( { map.m_file, map.m_name, map.m_chapter, course_name( map.m_chapter ), first_level } );
				course = map.m_chapter;
			}

			return points;
		}
	}

	const std::vector< start_point_t >& start_points( ) {
		static const std::vector< start_point_t > points = list_start_points( );
		return points;
	}

	const char* PartnerSession::start( robot_t, const start_point_t& ) {
		return "A full run with a recorded partner can't be played yet";
	}

	void PartnerSession::stop( ) {
	}

	bool PartnerSession::active( ) const noexcept {
		return false;
	}
}

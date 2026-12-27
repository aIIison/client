#include "partner_session/partner_session.h"

#include "partner_segments.h"
#include "tests.h"

#include <cstdio>
#include <cstring>

// a full coop run with a recorded partner: where it can start.
namespace p2sr::tests {
	namespace {
		using namespace partner_session;

		// the list is the run's levels as the shipped segments have them, without the hub.
		bool test_start_points( ) {
			const std::vector< start_point_t >& points = start_points( );
			std::size_t                         next{ };

			for( const partner_sets::segment_t& segment : partner_sets::amc_sources( ).m_segments ) {
				if( segment.m_visit != 0 )
					continue;

				if( next >= points.size( ) || segment.m_map != points[ next ].m_map ) {
					std::printf( "    start points: %s isn't number %zu\n", segment.m_map.c_str( ), next );
					return false;
				}

				++next;
			}

			return next == points.size( );
		}

		bool test_start_point_courses( ) {
			const std::vector< start_point_t >& points = start_points( );
			std::uint8_t                        courses{ };

			for( const start_point_t& point : points ) {
				if( point.m_first && point.m_course != ++courses )
					return false;

				if( point.m_course != courses || !point.m_course_name != !courses )
					return false;
			}

			return courses == 5 && std::strcmp( points[ 0 ].m_name, "Calibration Course" ) == 0 &&
			       std::strcmp( points[ 1 ].m_name, "Doors" ) == 0 &&
			       std::strcmp( points[ 1 ].m_course_name, "Team Building" ) == 0;
		}

		constexpr test_t tests[]{
		    { "partner session start points", test_start_points },
		    { "partner session courses", test_start_point_courses },
		};
	}

	test_table_t partner_session_tests( ) noexcept {
		return make_table( tests );
	}
}

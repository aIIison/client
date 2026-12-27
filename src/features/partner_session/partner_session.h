#pragma once

#include "robot.h"

#include <cstdint>
#include <vector>

// a full coop run (Cooperative: All Main Courses) with a recorded partner, in Solo Co-op and practice mode only: each
// level plays its own segment (partner_sets/) after the last one (docs/recorded-partner-plan.md, "A session").
namespace p2sr::partner_session {
	// where a session can start. the names are literals.
	struct start_point_t {
		const char*  m_map{ };          // "mp_coop_doors"
		const char*  m_name{ };         // "Doors"
		std::uint8_t m_course{ };       // 1 to 5; 0 for the Calibration Course
		const char*  m_course_name{ };  // "Team Building"; null for the Calibration Course
		bool         m_first{ };        // its course's first level
	};

	// every one in the run's order: the Calibration Course, then the levels of courses 1 to 5. never the hub.
	const std::vector< start_point_t >& start_points( );

	class PartnerSession {
	public:
		// starts the level with the player as robot and the partner as the other one. null once it is on its way,
		// otherwise one line for the player that says why it can't. the segments have to be downloaded before.
		// one that starts in a course ends at that course's last exit, one at the Calibration Course with the run.
		const char* start( robot_t robot, const start_point_t& from );

		// the partner goes and the player keeps their robot. leaving for the menu, run mode or another map does it, too.
		void stop( );

		bool active( ) const noexcept;
	};
}

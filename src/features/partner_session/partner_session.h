#pragma once

#include "component.h"
#include "events.h"
#include "recorded_partner/recorded_partner.h"
#include "robot.h"
#include "run_plan.h"

#include <cstdint>
#include <string>
#include <vector>

namespace p2sr::partner_sets {
	class PartnerSets;
}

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

	// the one on this map; null for a map a session can't start on.
	const start_point_t* find_start_point( const char* map ) noexcept;

	// how far a session from there goes, for the player: "Goes on to the end of Team Building."
	std::string goes_on_text( const start_point_t& from );

	// a level whose demos aren't read yet waits this long after its start, in server ticks.
	inline constexpr std::int32_t longest_wait{ 300 };

	// what a session asks of the client.
	struct sources_t {
		Events*                            m_events{ };
		partner_sets::PartnerSets*         m_sets{ };
		recorded_partner::RecordedPartner* m_partner{ };
		void*                              m_context{ };

		// closes a coop session with somebody online; null once there is none, else why it can't.
		const char* ( *m_leave_lobby )(void* context){ };

		// whether its setting has the recorded partner on. it plays in practice mode alone, so it isn't enabled in Run mode.
		bool ( *m_partner_on )( void* context ){ };

		// switches to practice mode; false when it isn't the player's to choose.
		bool ( *m_practise )( void* context ){ };

		// starts a coop map in Solo Co-op out of challenge mode.
		bool ( *m_start_map )( void* context, const char* map ){ };

		// how many courses the hub sees as finished (EngineBridge::set_finished_courses), and a global state's counter
		// (EngineBridge::set_server_global). both change the running game alone.
		bool ( *m_set_finished )( void* context, std::int32_t count ){ };
		bool ( *m_set_global )( void* context, const char* name, std::int32_t counter ){ };

		// a match session is there, or nobody can tell: the game would save the levels finished with the partner.
		bool ( *m_match_session )( void* context ){ };

		// and what a level's start marks as finished is never saved (EngineBridge::marks_unsaved).
		bool ( *m_marks_unsaved )( void* context ){ };

		// back to the main menu; false when the game took no command.
		bool ( *m_leave_map )( void* context ){ };

		// one line on the screen.
		void ( *m_notice )( void* context, const char* text ){ };

		// a session starts or ended: no fullgame run may go meanwhile.
		void ( *m_changed )( void* context, bool active ){ };

		// test mode: a player plays the partner's other half too (TestDrive::play_level). optional.
		bool ( *m_drive )( void* context, std::int32_t player, recorded_partner::replay_demo_t& demo,
		                   std::int32_t level_tick ){ };
	};

	class PartnerSession : public SelfAdding< PartnerSession, Component > {
	public:
		PartnerSession( );
		~PartnerSession( ) override;

		void        install( ) override;
		void        remove( ) override;
		void        first_frame( ) override;
		std::string status( ) const override;
		void        report( Report& report ) const override;

		bool install( const sources_t& sources );

		// starts the level with the player as robot: null once it is on its way, else why it can't, for the player. one
		// from a course ends with that course, one from the Calibration Course with the run. while a session with the
		// same robot goes, the level is a pick in it: a whole run stays one.
		const char* start( robot_t robot, const start_point_t& from );

		// why a run can't start there now, in one line for the player; null when nothing it can know of is in the way.
		const char* blocked( const start_point_t& from ) const;

		// the partner goes and the player keeps their robot. leaving for the menu, run mode or another map does it, too.
		void stop( );

		bool active( ) const noexcept;

		// -- a match session, which must never see one of its levels --

		// it is on, or it is over and the player is still in split screen in what it started.
		bool holds_level( ) const noexcept {
			return m_active || m_level_stays;
		}

		// ends the session and leaves the map. false when the game took no command.
		bool leave_level( );

		// it is in the hub, whose restart has to load it: the run skips Course 5's reveal by one.
		bool in_hub( ) const noexcept {
			return m_active && m_plan.level( ).hub( );
		}

		// test mode: the player is driven through the levels that start from now on.
		void drive_player( bool drive ) noexcept {
			m_drives = drive;
		}

	private:
		// partner_session_client.cpp: what it asks of the client.
		sources_t   client_sources( ) const;
		const char* leave_lobby( );
		bool        match_session( ) const;
		bool        practise( );
		bool        start_level( const char* map );
		void        run_changed( bool active );

		void on_map_loaded( const map_loaded_event_t& event );
		void on_level_start( const level_start_event_t& event );
		void on_frame( const frame_event_t& event );

		// what start( ) can't go on without; null when nothing is missing.
		const char* missing( const start_point_t& from ) const;

		// a level's run: asked for, taken once it is read, or left out.
		void ask( );
		bool take( );
		void go_without( const char* why );
		void read_next( );

		// whether what it started is left, and whether it has to go for a match session. true when that was all.
		bool make_way( const game_state_t& state );

		void tell_hub_restart( );
		void begin_story( );
		void finish( );

		sources_t m_sources{ };
		bool      m_active{ };
		robot_t   m_robot{ robot_t::none };  // the player's
		RunPlan   m_plan;

		bool         m_waits{ };          // for the level's demos
		bool         m_loaded{ };         // a map loaded since the last level start
		bool         m_story_starts{ };   // GLaDOS's lines are still to be made unsaid
		std::int32_t m_level_tick{ -1 };  // the level's start, -1 before
		bool         m_drives{ };
		bool         m_hub_told{ };  // that the run restarts the hub here

		// for a match session.
		bool m_level_stays{ };  // the session's last map isn't left yet
		bool m_leaving{ };      // the map
	};
}

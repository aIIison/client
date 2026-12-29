#include "partner_session/partner_session.h"

#include "partner_segments.h"
#include "partner_session/run_plan.h"
#include "recorded_partner/level_end.h"
#include "recorded_partner/run_start_watch.h"
#include "tests.h"

#include <cstdio>
#include <cstring>
#include <vector>

// a full coop run with a recorded partner: where it can start, which level comes next and when one is over. a whole
// session is in test_full_run.cpp.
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

		start_point_t point( const char* map ) {
			for( const start_point_t& one : start_points( ) ) {
				if( std::strcmp( one.m_map, map ) == 0 )
					return one;
			}

			return { };
		}

		bool in( const RunPlan& plan, const char* map, std::int32_t visit ) {
			return plan.level( ).m_map && std::strcmp( plan.level( ).m_map, map ) == 0 && plan.level( ).m_visit == visit;
		}

		// from the Calibration Course, every segment of the shipped list comes in its order, and nothing after.
		bool test_whole_run( ) {
			RunPlan plan;
			plan.start( point( "mp_coop_start" ) );
			run_level_t next{ "mp_coop_start" };

			for( const partner_sets::segment_t& segment : partner_sets::amc_sources( ).m_segments ) {
				if( !next.m_map || segment.m_map != next.m_map || segment.m_visit != next.m_visit ) {
					std::printf( "    whole run: %s, visit %d, doesn't come next\n", segment.m_map.c_str( ),
					             segment.m_visit );
					return false;
				}

				if( plan.loaded( next.m_map ) != loaded_t::another )
					return false;

				next = plan.next( );
			}

			return !next.m_map && plan.loaded( "mp_coop_credits" ) == loaded_t::over;
		}

		// it ends with its course, wherever it started in it.
		bool test_one_course( ) {
			RunPlan plan;
			plan.start( point( "mp_coop_wall_2" ) );

			if( plan.loaded( "mp_coop_wall_2" ) != loaded_t::another || !in( plan, "mp_coop_wall_2", 0 ) )
				return false;

			if( std::strcmp( plan.next( ).m_map, "mp_coop_catapult_wall_intro" ) != 0 )
				return false;

			if( plan.loaded( "mp_coop_wall_2" ) != loaded_t::again || plan.loaded( "mp_coop_wall_5" ) != loaded_t::another )
				return false;

			return !plan.next( ).m_map && plan.loaded( hub_map ) == loaded_t::over;
		}

		// a level picked in another course goes on with that course, any other map ends the session.
		bool test_picks( ) {
			RunPlan plan;
			plan.start( point( "mp_coop_doors" ) );
			plan.loaded( "mp_coop_doors" );

			if( plan.loaded( "mp_coop_tbeam_end" ) != loaded_t::another || plan.next( ).m_map )
				return false;

			if( plan.loaded( "mp_coop_separation_1" ) != loaded_t::over || plan.loaded( nullptr ) != loaded_t::over )
				return false;

			// a pick in the whole run stays in it: the hub opens the course after the picked one.
			plan.start( point( "mp_coop_start" ) );
			plan.loaded( "mp_coop_start" );
			plan.loaded( "mp_coop_fan" );

			return plan.loaded( hub_map ) == loaded_t::another && in( plan, hub_map, 3 ) && plan.finished_courses( ) == 2;
		}

		bool test_hub_visits( ) {
			RunPlan plan;
			plan.start( point( "mp_coop_start" ) );
			plan.loaded( "mp_coop_start" );

			// a restart of an earlier visit is the same one.
			if( plan.loaded( hub_map ) != loaded_t::another || !in( plan, hub_map, 1 ) || plan.finished_courses( ) != 0 )
				return false;

			if( plan.loaded( hub_map ) != loaded_t::again || !in( plan, hub_map, 1 ) )
				return false;

			// the one before Course 5 is the run's skip, once.
			plan.loaded( "mp_coop_tbeam_end" );

			if( plan.loaded( hub_map ) != loaded_t::another || !in( plan, hub_map, 5 ) || plan.finished_courses( ) != 4 )
				return false;

			if( plan.loaded( hub_map ) != loaded_t::another || !in( plan, hub_map, 6 ) || plan.finished_courses( ) != 4 )
				return false;

			return plan.loaded( hub_map ) == loaded_t::again && in( plan, hub_map, 6 ) &&
			       std::strcmp( plan.next( ).m_map, "mp_coop_paint_come_along" ) == 0;
		}

		// the exits' relays by how their names end, and nothing else.
		bool test_level_ends( ) {
			using recorded_partner::ends_level;

			for( const char* name : { "rl_start_exit", "InstanceAuto8-rl_start_exit", "track3-rl_start_exit",
			                          "@relay_explode_bots_transition", "track5-relay_open_doors" } ) {
				if( !ends_level( { name, "logic_relay", "Trigger", "", 0 } ) )
					return false;
			}

			return !ends_level( { "rl_start_exit", "logic_relay", "Enable", "", 0 } ) &&
			       !ends_level( { "rl_start_exit", "logic_branch", "Trigger", "", 0 } ) &&
			       !ends_level( { "rl_start_exit_finished", "logic_relay", "Trigger", "", 0 } ) &&
			       !ends_level( { nullptr, "logic_relay", "Trigger", "", 0 } );
		}

		// the last tick in its lift of a robot that is somewhere else from 100 to the end.
		std::int32_t last_of( float step, std::int32_t end ) {
			std::vector< demos::demo_moment_t > moments;

			for( std::int32_t tick = 90; tick <= end; ++tick )
				moments.push_back( { tick, { tick < 100 ? 0.0f : step, 0.0f, 0.0f }, { }, { }, 0, 0, tick } );

			return recorded_partner::last_in_lift( moments );
		}

		// put into the tube it is; not when it only walks there, or the ride is too short to be one.
		bool test_last_in_lift( ) {
			return last_of( 116.0f, 616 ) == 98 && last_of( 5.0f, 616 ) == -1 && last_of( 116.0f, 200 ) == -1 &&
			       recorded_partner::last_in_lift( { } ) == -1;
		}

		// the held start came on its tick, a later one when the frame sees it, and one that never waited isn't told.
		bool test_run_start_watch( ) {
			recorded_partner::RunStartWatch held;

			if( held.sees( true, 98, 100 ) >= 0 || held.sees( false, 102, 100 ) != 100 )
				return false;

			if( held.sees( false, 103, 100 ) >= 0 || held.tick( ) != 100 )
				return false;

			recorded_partner::RunStartWatch late;

			if( late.sees( true, 140, 100 ) >= 0 || late.sees( false, 141, 100 ) != 141 )
				return false;

			recorded_partner::RunStartWatch loaded;
			loaded.sees( true, 100, 150 );
			loaded.loaded( );

			// the savestate is from after the start.
			if( loaded.sees( false, 400, 150 ) != -1 || loaded.tick( ) != -1 )
				return false;

			recorded_partner::RunStartWatch never;

			return never.sees( false, 100, 100 ) < 0 && never.sees( false, 101, 100 ) < 0 && never.tick( ) < 0;
		}

		constexpr test_t tests[]{
		    { "partner session start points", test_start_points },
		    { "partner session courses", test_start_point_courses },
		    { "partner session whole run", test_whole_run },
		    { "partner session one course", test_one_course },
		    { "partner session picks", test_picks },
		    { "partner session hub visits", test_hub_visits },
		    { "partner session level ends", test_level_ends },
		    { "partner session last in lift", test_last_in_lift },
		    { "partner session run start", test_run_start_watch },
		};
	}

	test_table_t partner_session_tests( ) noexcept {
		return make_table( tests );
	}
}

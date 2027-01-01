// which maps are a fullgame run's: on any other the run waits, and only the map it leads to ends it.

#include "coop/coop_lobby_screen.h"
#include "events.h"
#include "fullgame/fullgame.h"
#include "fullgame_test_support.h"
#include "game_maps.h"
#include "report_test_support.h"
#include "run/run_mode.h"
#include "run_mode_test_support.h"
#include "store.h"
#include "test_support.h"
#include "tests.h"

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

namespace p2sr::tests {
	namespace {
		using timer::timer_state_t;

		// a map that is none of a single player run's, and how it is played.
		struct foreign_map_t {
			const char* m_what;
			const char* m_map;
			bool        m_challenge;
			bool        m_demo;
			coop_role_t m_role;
		};

		constexpr foreign_map_t foreign_maps[]{
		    { "challenge mode", "sp_a2_sphere_peek", true, false, coop_role_t::none },
		    { "a demo", "sp_a2_sphere_peek", false, true, coop_role_t::none },
		    { "a workshop map", "workshop/123/some_map", false, false, coop_role_t::none },
		    { "a coop map", "mp_coop_doors", false, false, coop_role_t::host },
		};

		bool running( const fullgame_rig_t& rig ) {
			return rig.m_timer.state( ) == timer_state_t::running;
		}

		bool finished_at( const fullgame_rig_t& rig, std::int32_t ticks ) {
			return rig.m_timer.state( ) == timer_state_t::finished && rig.m_timer.ticks( ) == ticks;
		}

		bool run_is( const fullgame_rig_t& rig, std::int32_t ticks, std::size_t splits ) {
			return running( rig ) && rig.m_timer.ticks( ) == ticks && rig.m_timer.split_count( ) == splits;
		}

		// out of the level, with a few frames at the menu.
		void to_menu( fullgame_rig_t& rig ) {
			const coop_role_t role  = rig.m_state.m_coop_role;
			rig.m_state.m_coop_role = coop_role_t::none;
			rig.m_state.m_map[ 0 ]  = '\0';
			rig.frame( 0 );
			rig.frame( 0 );
			rig.m_state.m_coop_role = role;
		}

		// loads the map, which may take challenge mode or a demo, and sends what would start, split and end a run.
		void enter( fullgame_rig_t& rig, const foreign_map_t& foreign ) {
			rig.m_state.m_challenge_mode = foreign.m_challenge;
			rig.m_state.m_demo_playback  = foreign.m_demo;
			rig.m_state.m_coop_role      = foreign.m_role;
			rig.load( foreign.m_map, 50 );

			rig.input( "camera_intro", "TeleportToView", "", 60 );
			rig.input( "@glados", "RunScriptCode", "BBPortalPlaced()", 650 );
		}

		void visit( fullgame_rig_t& rig, const foreign_map_t& foreign ) {
			enter( rig, foreign );
			rig.level_end( 6050 );

			rig.m_state.m_challenge_mode = false;
			rig.m_state.m_demo_playback  = false;
			rig.m_state.m_coop_role      = coop_role_t::none;
		}

		// a chapter 3 run on its last map, 600 + 50 ticks in, at its level's end.
		bool at_the_end( fullgame_rig_t& rig ) {
			if( !rig.m_timer.set_category( "sp_ch3", false ) )
				return false;

			rig.load( "sp_a2_sphere_peek", 100 );
			rig.level_end( 700 );
			rig.load( "sp_a2_pull_the_rug", 50 );
			rig.level_end( 100 );

			return run_is( rig, 650, 1 );
		}

		// the same through all of its maps.
		bool at_the_end_of_all( fullgame_rig_t& rig ) {
			if( !rig.m_timer.set_category( "sp_ch3", false ) )
				return false;

			rig.load( "sp_a2_sphere_peek", 100 );
			rig.level_end( 700 );
			pass_maps_to( rig, "sp_a2_pull_the_rug" );
			rig.load( "sp_a2_pull_the_rug", 50 );
			rig.level_end( 100 );

			return running( rig ) && rig.m_timer.ticks( ) == 650 && rig.m_timer.counts( );
		}

		// -- the rules --

		// every official map belongs to the runs of its game mode, and to no others.
		bool test_fullgame_run_maps( ) {
			const fullgame::category_t& alone = *fullgame::find_category( "sp_ch3", false );
			const fullgame::category_t& coop  = *fullgame::find_category( "coop_c1", false );

			bool passed = true;

			for( std::size_t index = 0; index < game_map_count; ++index ) {
				const cm_map_t& map      = game_maps( )[ index ];
				const bool      coop_map = map.m_mode == cm_mode_t::coop;
				passed                   = passed && fullgame::run_map( coop, map.m_file ) == coop_map &&
				         fullgame::run_map( alone, map.m_file ) != coop_map;
			}

			// nothing else is one.
			for( const char* map : { "", "workshop/123/sp_a1_intro1", "sp_a1_intro8" } )
				passed = passed && !fullgame::run_map( alone, map ) && !fullgame::run_map( coop, map );

			return passed;
		}

		// where each chapter and course leads, by the game's own transition scripts.
		bool test_fullgame_leads_to( ) {
			struct lead_t {
				const char* m_category;
				const char* m_next;
			};
			constexpr lead_t leads[]{
			    { "sp_ch1", "sp_a2_laser_intro" },
			    { "sp_ch2", "sp_a2_sphere_peek" },
			    { "sp_ch3", "sp_a2_column_blocker" },
			    { "sp_ch4", "sp_a2_bts3" },
			    { "sp_ch5", "sp_a3_00" },
			    { "sp_ch6", "sp_a3_speed_ramp" },
			    { "sp_ch7", "sp_a4_intro" },
			    { "sp_ch8", "sp_a4_finale1" },
			    { "coop_c1", "mp_coop_lobby_3" },
			    { "coop_c4", "mp_coop_lobby_2" },
			    { "solo_c2", "mp_coop_lobby_3" },
			};

			for( const lead_t& lead : leads ) {
				const fullgame::category_t& category = *fullgame::find_category( lead.m_category, false );
				const char* const           last     = category.m_ends[ 0 ].m_map;
				const bool                  leads_on = fullgame::leads_to( category, last, lead.m_next );
				const bool                  only     = !fullgame::leads_to( category, last, category.m_first_map ) &&
				                  !fullgame::leads_to( category, last, last ) && !fullgame::leads_to( category, last, "" );

				if( !leads_on || !only ) {
					std::printf( "  %s: leads_on=%d only=%d\n", lead.m_category, leads_on, only );
					return false;
				}
			}

			return true;
		}

		// -- a map that isn't the run's --

		// no run starts on one, though the chapter's first map is among them.
		bool test_fullgame_foreign_starts( ) {
			for( const char* category : { "sp", "sp_ch3", "coop_c1" } ) {
				for( const foreign_map_t& foreign : foreign_maps ) {
					fullgame_rig_t rig;
					rig.m_events.set_available( event_t::coop_level_resume, true );
					rig.m_events.set_available( event_t::coop_level_transition, true );

					if( !rig.install( nullptr ) || !rig.m_timer.set_category( category, false ) )
						return false;

					// a coop map is a coop course's own.
					if( rig.m_timer.category( ).m_coop && foreign.m_role != coop_role_t::none )
						continue;

					// the first map of the full game too, in challenge mode or a demo.
					foreign_map_t first = foreign;
					if( foreign.m_challenge || foreign.m_demo )
						first.m_map = rig.m_timer.category( ).m_first_map;

					// a course starts at its first map's resume.
					enter( rig, first );
					rig.m_events.dispatch( coop_level_resume_event_t{ first.m_map, 700 } );
					const bool idle = rig.m_timer.state( ) == timer_state_t::idle;
					visit( rig, first );

					if( !idle || rig.m_timer.state( ) != timer_state_t::idle ) {
						std::printf( "  %s started in %s\n", category, foreign.m_what );
						return false;
					}
				}
			}

			return true;
		}

		// a single player run left open in its first map waits on each of them: no split, no time, no end, with the
		// loads counted or not. the first map again goes on, the next one splits.
		bool waits_and_goes_on( const foreign_map_t& foreign, bool load_removal ) {
			fullgame_rig_t rig;
			if( !rig.install( nullptr ) )
				return false;

			rig.m_timer.set_load_removal( load_removal );
			rig.load( "sp_a1_intro1", 100 );
			rig.input( "camera_intro", "TeleportToView", "", 200 );
			rig.level_end( 1200 );

			// the load away counts until the foreign map is there: 4 seconds in the rig.
			const std::int32_t left = load_removal ? 1000 : 1240;
			enter( rig, foreign );
			const bool waits = run_is( rig, left, 0 ) && rig.m_timer.waiting( );
			rig.level_end( 6050 );
			visit( rig, foreign );
			to_menu( rig );
			const bool still = run_is( rig, left, 0 ) && rig.m_timer.waiting( );

			// the first map again, from a save: no split. its load counts from the map on, 2 seconds and a frame.
			const std::int32_t loaded = load_removal ? 0 : 121;
			rig.load( "sp_a1_intro1", 300 );
			rig.frame( 400 );
			const bool same = run_is( rig, left + loaded + 100, 0 ) && !rig.m_timer.waiting( );

			// another one between two maps: the next map gets the first one's split.
			rig.level_end( 500 );
			const std::int32_t ended = left + loaded + 200;
			visit( rig, foreign );
			rig.load( "sp_a1_intro2", 50 );
			const std::int32_t split = ended + ( load_removal ? 0 : 240 );
			const bool         next  = rig.m_timer.split_count( ) == 1 && split_is( rig.m_timer, 0, "Container Ride", split );
			rig.frame( 60 );
			const bool on = run_is( rig, split + loaded + 10, 1 );

			if( !( waits && still && same && next && on ) )
				std::printf( "  %s, loads %s: waits=%d still=%d same=%d next=%d on=%d (%d ticks)\n", foreign.m_what,
				             load_removal ? "removed" : "counted", waits, still, same, next, on,
				             static_cast< int >( rig.m_timer.ticks( ) ) );

			return waits && still && same && next && on;
		}

		bool test_fullgame_waits( ) {
			bool passed = true;

			for( const foreign_map_t& foreign : foreign_maps ) {
				passed = waits_and_goes_on( foreign, true ) && passed;
				passed = waits_and_goes_on( foreign, false ) && passed;
			}

			return passed;
		}

		// the menu counts with SLA, a chamber played from it doesn't.
		bool test_fullgame_waits_sla( ) {
			fullgame_rig_t rig;
			if( !rig.install( nullptr ) || !rig.m_timer.set_category( "sp_sla", true ) )
				return false;

			rig.load( "sp_a1_intro1", 100 );
			rig.input( "camera_intro", "TeleportToView", "", 200 );
			rig.level_end( 1200 );
			rig.m_state.m_map[ 0 ] = '\0';
			rig.frame( 0, 1.0f );
			const bool menu = run_is( rig, 1060, 0 );

			// nor does the menu after it, also when a setting changes there, which reads the category again.
			visit( rig, foreign_maps[ 0 ] );
			to_menu( rig );
			rig.m_timer.set_start_choice( "vault" );
			rig.m_timer.set_category( "sp_sla", true );
			to_menu( rig );
			rig.load( "sp_a1_intro2", 50 );

			return menu && run_is( rig, 1060, 1 );
		}

		// a chapter's first and last chamber in challenge mode, then any map: no run at all.
		bool test_fullgame_challenge_chapter( ) {
			const TempFolder folder{ "fullgame_maps" };
			fullgame_rig_t   rig;
			if( !rig.install( folder.path( ) ) || !rig.m_timer.set_category( "sp_ch3", false ) )
				return false;

			rig.m_state.m_challenge_mode = true;
			rig.load( "sp_a2_sphere_peek", 100 );
			rig.level_end( 700 );
			rig.load( "sp_a2_pull_the_rug", 50 );
			rig.level_end( 350 );
			rig.load( "sp_a2_column_blocker", 50 );

			chamber_stats_t stats{ };

			return rig.m_timer.state( ) == timer_state_t::idle && rig.flush( folder.path( ) ) &&
			       !rig.m_store.chamber( "sp_a2_sphere_peek", "fullgame:sp_ch3_bets", stats );
		}

		// some starts turn challenge mode on only once the level runs: what that chamber began is no run, and a run
		// that is further on waits.
		bool test_fullgame_late_challenge( ) {
			fullgame_rig_t rig;
			if( !rig.install( nullptr ) || !rig.m_timer.set_category( "sp_ch3", false ) )
				return false;

			rig.load( "sp_a2_sphere_peek", 100 );
			rig.m_state.m_challenge_mode = true;
			rig.frame( 101 );
			const bool none = rig.m_timer.state( ) == timer_state_t::idle;
			rig.level_end( 700 );
			rig.m_state.m_challenge_mode = false;

			// a run on its second map.
			rig.load( "sp_a2_sphere_peek", 100 );
			rig.level_end( 700 );
			rig.load( "sp_a2_ricochet", 50 );
			rig.level_end( 150 );
			rig.load( "sp_a2_ricochet", 50 );
			rig.m_state.m_challenge_mode = true;
			rig.frame( 51 );
			rig.level_end( 900 );
			rig.m_state.m_challenge_mode = false;

			return none && run_is( rig, 701, 1 ) && rig.m_timer.waiting( );
		}

		// challenge mode switched on in the middle of one of the run's levels doesn't take away what was played of it.
		bool test_fullgame_challenge_midway( ) {
			fullgame_rig_t rig;
			if( !rig.install( nullptr ) || !rig.m_timer.set_category( "sp_ch3", false ) )
				return false;

			// 600 ticks, then 5000 on the second map.
			rig.load( "sp_a2_sphere_peek", 100 );
			rig.level_end( 700 );
			rig.load( "sp_a2_ricochet", 50 );
			rig.frame( 5050 );
			rig.m_state.m_challenge_mode = true;
			rig.frame( 5050 );
			rig.level_end( 5900 );
			const bool kept = run_is( rig, 5600, 1 );

			// the same map out of challenge mode goes on from there.
			rig.m_state.m_challenge_mode = false;
			rig.load( "sp_a2_ricochet", 50 );
			rig.level_end( 150 );

			return kept && run_is( rig, 5700, 1 );
		}

		// nor does what would end a run in a chamber whose challenge mode came on late.
		bool test_fullgame_late_finale( ) {
			fullgame_rig_t rig;
			if( !rig.install( nullptr ) || !rig.m_timer.set_category( "sp_ch9", false ) )
				return false;

			rig.load( "sp_a4_finale1", 100 );
			rig.level_end( 700 );
			rig.load( "sp_a4_finale4", 50 );
			rig.m_state.m_challenge_mode = true;
			rig.frame( 50 );
			rig.input( "@glados", "RunScriptCode", "BBPortalPlaced()", 650 );

			return run_is( rig, 600, 1 ) && rig.m_timer.waiting( );
		}

		// a coop level that gets challenge mode before its resume waits too, so leaving it for the hub ends nothing.
		bool test_fullgame_late_coop_challenge( ) {
			fullgame_rig_t rig;
			rig.m_events.set_available( event_t::coop_level_resume, true );
			rig.m_events.set_available( event_t::coop_level_transition, true );
			rig.m_state.m_coop_role = coop_role_t::host;

			if( !rig.install( nullptr ) || !rig.m_timer.set_category( "coop_c1", false ) )
				return false;

			// one map of the course.
			rig.load( "mp_coop_doors", 100 );
			rig.m_events.dispatch( coop_level_resume_event_t{ "mp_coop_doors", 100 } );
			transition( rig, 200 );
			rig.level_end( 200 );

			// its last map as a chamber, then the hub.
			rig.load( "mp_coop_teambts", 50 );
			rig.m_state.m_challenge_mode = true;
			rig.frame( 51 );
			const bool waits = rig.m_timer.waiting( );
			rig.level_end( 900 );
			rig.m_state.m_challenge_mode = false;
			rig.load( "mp_coop_lobby_3", 0 );

			return waits && running( rig ) && rig.m_timer.ticks( ) == 100;
		}

		// -- what ends a run --

		// the last map of a chapter ends the run only when the next one follows straight on it.
		bool test_fullgame_chapter_end( ) {
			// on to the next map: the time of the level's end.
			fullgame_rig_t real;
			if( !real.install( nullptr ) || !at_the_end( real ) )
				return false;

			real.load( "sp_a2_column_blocker", 500 );
			const bool finished = finished_at( real, 650 ) && split_is( real.m_timer, 1, "Pull the Rug", 650 );

			// given up to the menu: neither the next map nor any other one finishes it.
			bool given_up = true;

			for( const char* map : { "sp_a2_column_blocker", "sp_a1_intro4" } ) {
				fullgame_rig_t rig;
				if( !rig.install( nullptr ) || !at_the_end( rig ) )
					return false;

				to_menu( rig );
				rig.load( map, 500 );
				given_up = given_up && run_is( rig, 650, 2 );
			}

			// straight to another map of the game: the usual split, and the run goes on.
			fullgame_rig_t other;
			if( !other.install( nullptr ) || !at_the_end( other ) )
				return false;

			other.load( "sp_a1_intro4", 500 );
			const bool elsewhere = run_is( other, 650, 2 );

			if( !( finished && given_up && elsewhere ) )
				std::printf( "  finished=%d given_up=%d elsewhere=%d\n", finished, given_up, elsewhere );

			return finished && given_up && elsewhere;
		}

		// a map that isn't the run's after the last one ends nothing. back in the last map, its real end still does.
		bool test_fullgame_end_after_foreign( ) {
			bool passed = true;

			for( const foreign_map_t& foreign : foreign_maps ) {
				fullgame_rig_t rig;
				if( !rig.install( nullptr ) || !at_the_end( rig ) )
					return false;

				// the next chapter's first chamber in challenge mode is the closest to a finish.
				foreign_map_t next = foreign;
				if( foreign.m_challenge )
					next.m_map = "sp_a2_column_blocker";

				visit( rig, next );
				const bool open = run_is( rig, 650, 1 );
				rig.load( "sp_a2_pull_the_rug", 50 );
				rig.level_end( 80 );
				rig.load( "sp_a2_column_blocker", 500 );

				if( !open || !finished_at( rig, 680 ) || rig.m_timer.split_count( ) != 2 ) {
					std::printf( "  %s: open=%d ticks=%d\n", foreign.m_what, open, static_cast< int >( rig.m_timer.ticks( ) ) );
					passed = false;
				}
			}

			return passed;
		}

		// the chapter's first map again, from its last one or after a chamber: a reset, and the next run begins.
		bool test_fullgame_new_game( ) {
			for( const bool chamber : { false, true } ) {
				const TempFolder folder{ "fullgame_maps" };
				fullgame_rig_t   rig;
				if( !rig.install( folder.path( ) ) || !at_the_end_of_all( rig ) )
					return false;

				if( chamber )
					visit( rig, foreign_maps[ 0 ] );

				rig.load( "sp_a2_sphere_peek", 100 );
				rig.frame( 130 );
				const bool again = run_is( rig, 30, 0 );

				chamber_stats_t stats{ };
				const bool      stored = rig.flush( folder.path( ) ) &&
				                    rig.m_store.chamber( "sp_a2_sphere_peek", "fullgame:sp_ch3_bets", stats );
				if( !again || !stored || stats.m_attempts != 1 || stats.m_finished != 0 ) {
					std::printf( "  chamber=%d again=%d stored=%d finished=%d\n", chamber, again, stored,
					             static_cast< int >( stats.m_finished ) );
					return false;
				}
			}

			return true;
		}

		// whether a demo has this of how the run began.
		bool run_began( const fullgame_rig_t& rig, const char* began ) {
			const std::string said = states_of( rig.m_timer )[ "autosplitter" ];
			const std::string told = std::string{ " start=new_game began=" } + began + " ";

			if( said.find( told ) != std::string::npos )
				return true;

			std::printf( "  %s, expected %s\n", said.c_str( ), began );

			return false;
		}

		// a chapter's start rule is its first map's load, which a save's is too. the run says which it was, and keeps it
		// whatever its later loads are.
		bool test_fullgame_began( ) {
			const char*    level{ "new_level" };
			fullgame_rig_t rig;

			fullgame::fullgame_sources_t sources{ &rig.m_events, nullptr, nullptr, &fixed_clock };
			sources.m_level_began   = []( void* context ) { return *static_cast< const char** >( context ); };
			sources.m_level_context = &level;

			if( !rig.m_timer.install( sources ) || !rig.m_timer.set_category( "sp_ch3", false ) )
				return false;

			checks_t expect;
			expect( run_began( rig, "none" ) );

			// a fresh start, and a death that loads a save.
			rig.load( "sp_a2_sphere_peek", 100 );
			expect( run_began( rig, "new_level" ) );
			rig.level_end( 200 );
			level = "save";
			rig.load( "sp_a2_sphere_peek", 150 );
			expect( run_began( rig, "new_level" ) );

			// a save that begins a run, and the map after it.
			rig.m_timer.reset_run( );
			expect( run_began( rig, "none" ) );
			rig.load( "sp_a2_sphere_peek", 100 );
			expect( run_began( rig, "save" ) );
			rig.level_end( 200 );
			level = "transition";
			rig.load( "sp_a2_ricochet", 0 );
			expect( run_began( rig, "save" ) );

			// nobody can ask the level.
			sources.m_level_began = nullptr;
			expect( rig.m_timer.install( sources ) && rig.m_timer.set_category( "sp_ch3", false ) );
			rig.load( "sp_a2_sphere_peek", 100 );
			expect( run_began( rig, "unknown" ) );

			return expect.m_passed;
		}

		// a full game run left open isn't ended by the moon shot in a challenge mode Finale 4.
		bool test_fullgame_challenge_finale( ) {
			fullgame_rig_t rig;
			if( !rig.install( nullptr ) )
				return false;

			rig.load( "sp_a1_intro1", 100 );
			rig.input( "camera_intro", "TeleportToView", "", 200 );
			rig.level_end( 1200 );
			to_menu( rig );

			// nor by challenge mode that comes on before the chamber's map loads.
			rig.m_state.m_challenge_mode = true;
			to_menu( rig );
			visit( rig, { "Finale 4", "sp_a4_finale4", true, false, coop_role_t::none } );

			return run_is( rig, 1000, 0 );
		}

		// -- coop --

		// a course run on its last map after 100 ticks there, timed by the rules or without their events.
		bool course_at_last_map( fullgame_rig_t& rig, const char* category, bool rules ) {
			rig.m_events.set_available( event_t::coop_level_resume, rules );
			rig.m_events.set_available( event_t::coop_level_transition, rules );
			rig.m_state.m_coop_role = coop_role_t::host;

			if( !rig.install( nullptr ) || !rig.m_timer.set_category( category, false ) )
				return false;

			rig.load( "mp_coop_doors", 100 );
			rig.m_events.dispatch( coop_level_resume_event_t{ "mp_coop_doors", 100 } );
			transition( rig, 200 );
			rig.level_end( 200 );
			rig.load( "mp_coop_teambts", 50 );
			rig.m_events.dispatch( coop_level_resume_event_t{ "mp_coop_teambts", 50 } );
			rig.frame( 150 );

			return run_is( rig, 200, 1 );
		}

		// a course ends with its last map's transition and the hub after it, online and in Solo Co-op.
		bool test_fullgame_course_end( ) {
			for( const char* category : { "coop_c1", "solo_c1" } ) {
				// the level led on.
				fullgame_rig_t real;
				if( !course_at_last_map( real, category, true ) )
					return false;

				transition( real, 150 );
				real.level_end( 400 );
				real.load( "mp_coop_lobby_3", 0 );
				const bool finished = finished_at( real, 200 );

				// challenge mode that comes on only after the transition takes nothing away.
				fullgame_rig_t late;
				if( !course_at_last_map( late, category, true ) )
					return false;

				transition( late, 150 );
				late.m_state.m_challenge_mode = true;
				late.level_end( 400 );
				late.m_state.m_challenge_mode = false;
				late.load( "mp_coop_lobby_3", 0 );
				const bool kept = finished_at( late, 200 );

				// left to the hub without it.
				fullgame_rig_t left;
				if( !course_at_last_map( left, category, true ) )
					return false;

				left.level_end( 150 );
				left.load( "mp_coop_lobby_3", 0 );
				const bool walked = run_is( left, 200, 2 );

				// given up in its transition, and the course started again in it.
				fullgame_rig_t menu;
				fullgame_rig_t again;
				if( !course_at_last_map( menu, category, true ) || !course_at_last_map( again, category, true ) )
					return false;

				transition( menu, 150 );
				menu.level_end( 160 );
				to_menu( menu );
				menu.load( "mp_coop_lobby_3", 0 );
				const bool given_up = run_is( menu, 200, 2 );

				transition( again, 150 );
				again.level_end( 160 );
				again.load( "mp_coop_doors", 0 );
				const bool reset = again.m_timer.state( ) == timer_state_t::idle;

				// without the rules' events the hub alone says it.
				fullgame_rig_t plain;
				if( !course_at_last_map( plain, category, false ) )
					return false;

				plain.level_end( 150 );
				plain.load( "mp_coop_lobby_3", 0 );
				const bool without = finished_at( plain, 200 );

				if( !( finished && kept && walked && given_up && reset && without ) ) {
					std::printf( "  %s: finished=%d kept=%d walked=%d given_up=%d reset=%d without=%d\n", category,
					             finished, kept, walked, given_up, reset, without );
					return false;
				}
			}

			return true;
		}

		// a workshop map in coop resumes and leads on like the game's own: none of it is a course run's.
		bool test_fullgame_coop_workshop( ) {
			fullgame_rig_t rig;
			if( !course_at_last_map( rig, "coop_c1", true ) )
				return false;

			rig.level_end( 150 );
			rig.load( "workshop/123/some_map", 0 );
			rig.m_events.dispatch( coop_level_resume_event_t{ "workshop/123/some_map", 10 } );
			rig.frame( 500 );
			transition( rig, 600 );
			rig.level_end( 700 );
			const bool waits = run_is( rig, 200, 1 );

			// nor is a chamber whose challenge mode is switched off in it.
			rig.m_state.m_challenge_mode = true;
			rig.load( "mp_coop_teambts", 0 );
			rig.m_state.m_challenge_mode = false;
			transition( rig, 300 );
			rig.level_end( 400 );
			const bool chamber = run_is( rig, 200, 1 );

			// its own map counts from its resume again.
			rig.load( "mp_coop_teambts", 50 );
			rig.m_events.dispatch( coop_level_resume_event_t{ "mp_coop_teambts", 60 } );
			rig.frame( 90 );

			return waits && chamber && run_is( rig, 230, 1 );
		}

		// -- the rest --

		// p2sr_status says that a run waits; the category it changes to ends it as anywhere.
		bool test_fullgame_waiting_status( ) {
			fullgame_rig_t rig;
			if( !rig.install( nullptr ) || !at_the_end( rig ) )
				return false;

			visit( rig, foreign_maps[ 2 ] );
			const std::string status = rig.m_timer.status( );
			const bool        said   = status.find( "waiting for one of its maps" ) != std::string::npos;

			// what marks a run still does on a map that isn't its own, as the run badge has it.
			rig.m_not_legal = 1;
			rig.load( "workshop/123/some_map", 0 );
			const bool marked = !rig.m_timer.counts( );

			return said && marked && rig.m_timer.set_category( "sp_ch4", false ) &&
			       rig.m_timer.state( ) == timer_state_t::idle;
		}

		// run mode and the timer both hear of a switch, as from the client.
		void switch_mode( fullgame_rig_t& rig, run_mode::RunMode& mode, run_mode_t to, run_mode_t from ) {
			mode.update( to, feature_values_t{ }, all_available( ) );
			rig.m_events.dispatch( mode_changed_event_t{ to, from } );
		}

		// a run left open while its player practises on another map is a practice run when it finishes: run mode's badge
		// and the timer both say so, and it is no PB.
		bool test_fullgame_practice_elsewhere( ) {
			const TempFolder  folder{ "fullgame_maps" };
			fullgame_rig_t    rig;
			run_mode::RunMode mode;

			run_mode::RunMode::sources_t sources{ };
			sources.m_events = &rig.m_events;

			if( !rig.install( folder.path( ) ) || !mode.install( sources ) )
				return false;

			mode.update( run_mode_t::run, feature_values_t{ }, all_available( ) );
			const bool open = at_the_end_of_all( rig );

			// Practice on a workshop map, and Run mode again before the run goes on.
			to_menu( rig );
			enter( rig, foreign_maps[ 2 ] );
			switch_mode( rig, mode, run_mode_t::practice, run_mode_t::run );
			rig.level_end( 6050 );
			to_menu( rig );
			switch_mode( rig, mode, run_mode_t::run, run_mode_t::practice );

			// the last map and its real end.
			rig.load( "sp_a2_pull_the_rug", 50 );
			const bool badge = mode.badge( ).has( run_mode::reason_t::practice_earlier );
			rig.level_end( 80 );
			rig.load( "sp_a2_column_blocker", 500 );
			const bool marked = finished_at( rig, 680 ) && rig.m_timer.practice( ) && !rig.m_timer.counts( );

			// no PB.
			chamber_stats_t stats{ };
			const bool      stored = rig.flush( folder.path( ) ) &&
			                    rig.m_store.chamber( "sp_a2_sphere_peek", "fullgame:sp_ch3_bets", stats );
			const bool no_pb = !stored || stats.m_pb_ticks == no_time;
			mode.remove( );

			if( !( open && badge && marked && no_pb ) )
				std::printf( "  open=%d badge=%d marked=%d no_pb=%d\n", open, badge, marked, no_pb );

			return open && badge && marked && no_pb;
		}

		// -- maps left out --

		// the maps a run comes to after its start, "" for the menu, and whether it left one out.
		struct route_t {
			const char* m_what;
			const char* m_category;
			const char* m_maps[ 6 ];
			bool        m_skipped;
		};

		constexpr route_t routes[]{
		    { "in order", "sp_ch3", { "sp_a2_sphere_peek", "sp_a2_ricochet", "sp_a2_bridge_intro" }, false },
		    { "a save of an earlier map",
		      "sp_ch3",
		      { "sp_a2_sphere_peek", "sp_a2_ricochet", "sp_a2_bridge_intro", "sp_a2_sphere_peek" },
		      false },
		    { "back, and on from the furthest",
		      "sp_ch4",
		      { "sp_a2_column_blocker", "sp_a2_laser_chaining", "sp_a2_triple_laser", "", "sp_a2_laser_chaining", "sp_a2_bts1" },
		      false },
		    { "a workshop map in between",
		      "sp_ch3",
		      { "sp_a2_sphere_peek", "", "workshop/123/some_map", "", "sp_a2_ricochet" },
		      false },
		    { "over the map without challenge mode",
		      "sp_ch5",
		      { "sp_a2_bts3", "sp_a2_bts4", "sp_a2_bts5", "sp_a2_bts6", "sp_a2_core" },
		      false },
		    { "without that map", "sp_ch5", { "sp_a2_bts3", "sp_a2_bts4", "sp_a2_bts5", "sp_a2_core" }, true },
		    { "a save of the last map", "sp_ch3", { "sp_a2_sphere_peek", "", "sp_a2_pull_the_rug" }, true },
		    { "back for the one left out",
		      "sp_ch3",
		      { "sp_a2_sphere_peek", "sp_a2_bridge_intro", "sp_a2_ricochet", "sp_a2_bridge_intro" },
		      true },
		    { "a course in order", "coop_c1", { "mp_coop_doors", "mp_coop_race_2", "mp_coop_laser_2" }, false },
		    { "a course over the hub",
		      "coop_c1",
		      { "mp_coop_doors", "mp_coop_race_2", "mp_coop_lobby_3", "mp_coop_laser_2" },
		      false },
		    { "a course without a level", "coop_c1", { "mp_coop_doors", "mp_coop_laser_2" }, true },
		    { "its last level picked in the hub",
		      "coop_c1",
		      { "mp_coop_doors", "mp_coop_lobby_3", "mp_coop_teambts" },
		      true },
		    { "any course from the hub",
		      "coop_any",
		      { "mp_coop_start", "mp_coop_lobby_3", "mp_coop_fling_3", "mp_coop_lobby_3", "mp_coop_paint_longjump_intro" },
		      false },
		    { "a full run without a level",
		      "coop_any",
		      { "mp_coop_start", "mp_coop_lobby_3", "mp_coop_doors", "mp_coop_laser_2" },
		      true },
		};

		// each run counts exactly when it left no map out.
		bool test_fullgame_routes( ) {
			bool passed = true;

			for( const route_t& route : routes ) {
				fullgame_rig_t rig;
				rig.m_events.set_available( event_t::coop_level_resume, false );
				rig.m_events.set_available( event_t::coop_level_transition, false );

				if( !rig.install( nullptr ) || !rig.m_timer.set_category( route.m_category, false ) )
					return false;

				if( rig.m_timer.category( ).m_coop )
					rig.m_state.m_coop_role = coop_role_t::host;

				for( const char* map : route.m_maps ) {
					if( !map )
						break;

					if( !map[ 0 ] ) {
						to_menu( rig );
						continue;
					}

					rig.load( map, 10 );
					rig.input( "teleport_start", "Enable", "", 20 );
					rig.level_end( 100 );
				}

				const bool right = running( rig ) && rig.m_timer.skipped_map( ) == route.m_skipped &&
				                   rig.m_timer.counts( ) != route.m_skipped;
				if( !right )
					std::printf( "  %s: state=%d skipped=%d\n", route.m_what, static_cast< int >( rig.m_timer.state( ) ),
					             rig.m_timer.skipped_map( ) );

				passed = passed && right;
			}

			return passed;
		}

		// a run that left maps out finishes and says so, but nothing of it is stored. the next one counts again.
		bool test_fullgame_skipped_finish( ) {
			const TempFolder folder{ "fullgame_skipped" };
			fullgame_rig_t   rig;
			if( !rig.install( folder.path( ) ) || !at_the_end( rig ) )
				return false;

			rig.load( "sp_a2_column_blocker", 500 );
			const std::string status = rig.m_timer.status( );
			const bool        said   = finished_at( rig, 650 ) && status.find( "skipped a map" ) != std::string::npos;

			chamber_stats_t stats{ };
			const bool      stored = rig.flush( folder.path( ) ) &&
			                    rig.m_store.chamber( "sp_a2_sphere_peek", "fullgame:sp_ch3_bets", stats );

			// all of its maps.
			rig.load( "sp_a2_sphere_peek", 100 );
			rig.level_end( 900 );
			pass_maps_to( rig, "sp_a2_column_blocker" );
			rig.load( "sp_a2_column_blocker", 500 );
			const bool whole = finished_at( rig, 800 ) && rig.m_timer.counts( ) && rig.flush( folder.path( ) ) &&
			                   rig.m_store.chamber( "sp_a2_sphere_peek", "fullgame:sp_ch3_bets", stats ) &&
			                   stats.m_pb_ticks == 800;

			if( !( said && !stored && whole ) )
				std::printf( "  said=%d stored=%d whole=%d\n", said, stored, whole );

			return said && !stored && whole;
		}

		// a guest checks the maps it sees; one that joins later starts with the map it comes to.
		bool test_fullgame_skipped_guest( ) {
			fullgame_rig_t rig;
			if( !rig.install( nullptr ) )
				return false;

			rig.m_state.m_coop_role = coop_role_t::guest;
			rig.load( "mp_coop_race_2", 10 );
			rig.level_end( 20 );
			const bool follows = rig.m_timer.follow_start( "coop_c1", 0 );
			rig.load( "mp_coop_laser_crusher", 10 );
			const bool joined = follows && !rig.m_timer.skipped_map( );

			rig.load( "mp_coop_teambts", 10 );
			const bool next = !rig.m_timer.skipped_map( );

			rig.level_end( 20 );
			const bool again = rig.m_timer.follow_start( "coop_c1", 0 );
			rig.load( "mp_coop_doors", 10 );
			rig.load( "mp_coop_laser_2", 10 );

			return joined && next && again && rig.m_timer.skipped_map( ) && rig.m_timer.following( );
		}

		// a gap after a game's transition, then another after a direct load.
		bool test_fullgame_any_transition( ) {
			fullgame_rig_t rig;
			if( !rig.install( nullptr ) || !rig.m_timer.set_category( "coop_any", false ) )
				return false;

			rig.m_state.m_coop_role = coop_role_t::host;
			rig.load( "mp_coop_start", 0 );
			rig.input( "teleport_start", "Enable", "", 1 );
			rig.level_end( 20 );
			rig.load( "mp_coop_doors", 0 );
			transition( rig, 30 );
			rig.level_end( 40 );
			rig.load( "mp_coop_laser_2", 0 );
			const bool allowed = running( rig ) && rig.m_timer.counts( );
			rig.level_end( 50 );
			rig.load( "mp_coop_teambts", 0 );

			return allowed && rig.m_timer.skipped_map( );
		}

		// visit a course from the hub and fire either outro on its own map.
		void play_course( fullgame_rig_t& rig, int course, const char* omit ) {
			rig.load( "mp_coop_lobby_3", 0 );
			rig.level_end( 10 );
			for( const cm_map_t& map : cm_maps ) {
				if( map.m_mode != cm_mode_t::coop || map.m_chapter != course || std::strcmp( map.m_file, omit ) == 0 )
					continue;

				rig.load( map.m_file, 0 );
				rig.input( "movie_outro", "PlayMovieForAllPlayers", "", 10 );
				rig.input( "vault-movie_outro", "PlayMovieForAllPlayers", "", 20 );
				rig.level_end( 30 );
			}
		}

		bool coop_finish( const char* category, bool six_first, const char* omit ) {
			fullgame_rig_t rig;
			rig.m_events.set_available( event_t::coop_level_resume, false );
			rig.m_events.set_available( event_t::coop_level_transition, false );
			if( !rig.install( nullptr ) || !rig.m_timer.set_category( category, false ) )
				return false;

			rig.m_state.m_coop_role = coop_role_t::host;
			rig.load( "mp_coop_start", 0 );
			rig.input( "teleport_start", "Enable", "", 1 );
			rig.level_end( 20 );

			if( six_first )
				play_course( rig, 6, omit );

			for( int course = 1; course <= 5; ++course )
				play_course( rig, course, omit );

			if( !six_first && std::strcmp( category, "coop_all" ) == 0 )
				play_course( rig, 6, omit );

			const bool skipped = omit[ 0 ] && std::strcmp( category, "coop_any" ) != 0;
			return rig.m_timer.state( ) == timer_state_t::finished && rig.m_timer.skipped_map( ) == skipped &&
			       rig.m_timer.counts( ) != skipped;
		}

		bool test_fullgame_required_courses( ) {
			// the hub used to hide the missing first chamber of a course.
			for( const char* id : { "coop_amc", "solo", "coop_any", "coop_all" } )
				if( !coop_finish( id, false, "" ) || !coop_finish( id, false, "mp_coop_doors" ) )
					return false;

			return coop_finish( "coop_all", true, "" ) && coop_finish( "coop_all", true, "mp_coop_separation_1" );
		}

		// the setup can change just for a start or finish input between frames.
		bool test_fullgame_boundary_checks( ) {
			fullgame_rig_t rig;
			if( !rig.install( nullptr ) )
				return false;

			rig.load( "sp_a1_intro1", 0 );
			rig.m_not_legal = 1;
			rig.m_timer.start( 10 );
			rig.m_not_legal = 0;
			rig.frame( 20 );
			const bool start      = rig.m_timer.not_legal( ) == 1;
			rig.m_state.m_loading = true;
			rig.m_not_legal       = 2;
			rig.frame( 30 );
			rig.m_state.m_loading = false;
			rig.m_not_legal       = 4;
			rig.m_timer.end_rule( 0, 40 );

			return start && rig.m_timer.not_legal( ) == 5 && !rig.m_timer.counts( );
		}

		// an online run of 150 ticks: the Calibration Course to its end, then 50 ticks of a chamber that ends without its
		// video.
		bool leaves_first_chamber( fullgame_rig_t& rig ) {
			rig.m_events.set_available( event_t::coop_level_resume, true );
			rig.m_events.set_available( event_t::coop_level_transition, true );
			rig.m_state.m_coop_role = coop_role_t::host;

			if( !rig.install( nullptr ) || !rig.m_timer.set_category( "coop_any", false ) )
				return false;

			rig.load( "mp_coop_start", 0 );
			rig.m_events.dispatch( coop_level_resume_event_t{ "mp_coop_start", 5 } );
			rig.input( "teleport_start", "Enable", "", 10 );
			transition( rig, 110 );
			rig.level_end( 120 );

			rig.load( "mp_coop_doors", 100 );
			rig.m_events.dispatch( coop_level_resume_event_t{ "mp_coop_doors", 100 } );
			rig.level_end( 150 );

			return run_is( rig, 150, 1 );
		}

		// the partner is lost in a chamber, and both go on in it from the lobby: the run keeps its time and splits, and the
		// menu adds nothing. but it doesn't count.
		bool test_fullgame_partner_lost( ) {
			fullgame_rig_t rig;
			if( !leaves_first_chamber( rig ) )
				return false;

			to_menu( rig );
			const bool kept = run_is( rig, 150, 1 ) && rig.m_timer.counts( );

			// what the lobby hears of it.
			const coop_lobby::lobby_run_t run  = rig.m_client.get< coop_lobby::CoopLobbyScreen >( ).own_run( );
			const bool                    told = text_is( run.m_level, "mp_coop_doors" ) && text_is( run.m_first_map, "mp_coop_start" ) &&
			                  text_is( run.m_category, "Cooperative: Any%" );

			// 30 more ticks in it.
			rig.load( "mp_coop_doors", 100 );
			rig.m_events.dispatch( coop_level_resume_event_t{ "mp_coop_doors", 100 } );
			rig.frame( 130 );

			// it has a mark now, for good.
			const bool marked = rig.m_timer.reconnected( ) && !rig.m_timer.counts( );
			rig.level_end( 130 );
			rig.load( "mp_coop_race_2", 0 );

			return kept && told && marked && run_is( rig, 180, 2 ) && rig.m_timer.reconnected( );
		}

		// the pause menu's Go to hub ends the level without its video: the run counts on, with its time and splits.
		// (a course's last level left this way: test_fullgame_course_end.)
		bool test_fullgame_go_to_hub( ) {
			fullgame_rig_t rig;
			if( !leaves_first_chamber( rig ) )
				return false;

			rig.load( "mp_coop_lobby_3", 0 );
			const bool left = run_is( rig, 150, 2 ) && split_is( rig.m_timer, 0, "Calibration Course", 100 );

			// 30 ticks there, and back into the same chamber.
			rig.m_events.dispatch( coop_level_resume_event_t{ "mp_coop_lobby_3", 0 } );
			rig.level_end( 30 );
			rig.load( "mp_coop_doors", 100 );
			const bool back = run_is( rig, 180, 3 ) && rig.m_timer.counts( );

			if( !( left && back ) )
				std::printf( "  left=%d back=%d ticks=%d splits=%d\n", left, back,
				             static_cast< int >( rig.m_timer.ticks( ) ),
				             static_cast< int >( rig.m_timer.split_count( ) ) );

			return left && back;
		}

		constexpr test_t tests[]{
		    { "fullgame run maps", test_fullgame_run_maps },
		    { "fullgame leads to", test_fullgame_leads_to },
		    { "fullgame foreign starts", test_fullgame_foreign_starts },
		    { "fullgame waits", test_fullgame_waits },
		    { "fullgame waits with SLA", test_fullgame_waits_sla },
		    { "fullgame challenge chapter", test_fullgame_challenge_chapter },
		    { "fullgame late challenge mode", test_fullgame_late_challenge },
		    { "fullgame challenge midway", test_fullgame_challenge_midway },
		    { "fullgame late finale", test_fullgame_late_finale },
		    { "fullgame late coop challenge", test_fullgame_late_coop_challenge },
		    { "fullgame chapter end", test_fullgame_chapter_end },
		    { "fullgame end after foreign", test_fullgame_end_after_foreign },
		    { "fullgame new game", test_fullgame_new_game },
		    { "fullgame began", test_fullgame_began },
		    { "fullgame challenge finale", test_fullgame_challenge_finale },
		    { "fullgame course end", test_fullgame_course_end },
		    { "fullgame coop workshop", test_fullgame_coop_workshop },
		    { "fullgame waiting status", test_fullgame_waiting_status },
		    { "fullgame practice elsewhere", test_fullgame_practice_elsewhere },
		    { "fullgame routes", test_fullgame_routes },
		    { "fullgame any transition", test_fullgame_any_transition },
		    { "fullgame required courses", test_fullgame_required_courses },
		    { "fullgame boundary checks", test_fullgame_boundary_checks },
		    { "fullgame partner lost", test_fullgame_partner_lost },
		    { "fullgame go to hub", test_fullgame_go_to_hub },
		    { "fullgame skipped finish", test_fullgame_skipped_finish },
		    { "fullgame skipped guest", test_fullgame_skipped_guest },
		};
	}

	const add_tests_t add{ tests };
}

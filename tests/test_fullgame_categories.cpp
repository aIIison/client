// the fullgame categories, their start rules and the chapter setups.

#include "config.h"
#include "events.h"
#include "fullgame/fullgame.h"
#include "fullgame_test_support.h"
#include "game_maps.h"
#include "report_test_support.h"
#include "store.h"
#include "test_support.h"
#include "tests.h"

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace p2sr::tests {
	namespace {
		// fires a rule's input when it is an entity rule; load and map end
		// rules come from the loads and level ends themselves.
		void fire( fullgame_rig_t& rig, const fullgame::rule_t& rule, std::int32_t tick ) {
			if( rule.m_kind == fullgame::rule_kind_t::entity )
				rig.input( rule.m_target_name, rule.m_input_name, rule.m_parameter ? rule.m_parameter : "", tick );
			else
				rig.frame( tick );
		}

		// the map the game leads on to from map.
		const char* next_map( const fullgame::category_t& category, const char* map ) {
			for( std::size_t index = 0; index < game_map_count; ++index ) {
				const char* next = game_maps( )[ index ].m_file;
				if( fullgame::leads_to( category, map, next ) )
					return next;
			}

			return "";
		}

		// one category, start to end: true when every step holds; says which didn't.
		bool plays_through( fullgame_rig_t& rig, const fullgame::category_t& category ) {
			rig.m_state.m_coop_role = category.m_coop ? coop_role_t::host : coop_role_t::none;

			// the category's rules and where it starts from.
			const fullgame::rule_t& start = fullgame::start_rule( category, rig.m_timer.start_choice( ) );
			const fullgame::rule_t& end   = category.m_ends[ 0 ];
			const std::int32_t      at    = fullgame::start_ticks( category, rig.m_timer.start_choice( ) );
			const char*             away  = category.m_coop ? "mp_coop_lobby_3" : "sp_a3_00";
			const char*             next  = next_map( category, end.m_map );

			// nowhere else: the start rule on another map starts nothing.
			rig.load( away, 0 );
			fire( rig, start, 10 );
			const bool not_elsewhere = rig.m_timer.state( ) == timer::timer_state_t::idle;

			// the start: the first map's load, or its input there.
			rig.level_end( 20 );
			rig.load( category.m_first_map, 100 );
			fire( rig, start, 100 );
			rig.frame( 160 );
			const bool started = rig.m_timer.state( ) == timer::timer_state_t::running &&
			                     rig.m_timer.ticks( ) == at + 60;

			// a death or save reload of the first map: the run goes on, no split.
			rig.level_end( 200 );
			rig.load( category.m_first_map, 50 );
			fire( rig, start, 50 );
			rig.frame( 80 );
			const bool kept = rig.m_timer.state( ) == timer::timer_state_t::running &&
			                  rig.m_timer.ticks( ) == at + 130 && rig.m_timer.split_count( ) == 0;

			// the end rule on another map: an entity end's input on the
			// first map, a map end rule's map change from the first map.
			if( end.m_kind == fullgame::rule_kind_t::entity )
				rig.input( end.m_target_name, end.m_input_name, end.m_parameter ? end.m_parameter : "", 90 );

			rig.level_end( 100 );
			rig.load( end.m_map, 0 );
			const bool not_ended = rig.m_timer.state( ) == timer::timer_state_t::running &&
			                       rig.m_timer.ticks( ) == at + 150 && rig.m_timer.split_count( ) == 1;

			// a death on the end map isn't its end.
			rig.level_end( 40 );
			rig.load( end.m_map, 0 );
			const bool death = rig.m_timer.state( ) == timer::timer_state_t::running &&
			                   rig.m_timer.ticks( ) == at + 190;

			// the end: the input, or the change to the next map; the
			// time stops at the level's end, whatever the next load takes.
			if( end.m_kind == fullgame::rule_kind_t::entity )
				rig.input( end.m_target_name, end.m_input_name, end.m_parameter ? end.m_parameter : "", 20 );
			else {
				rig.level_end( 20 );
				rig.load( next, 500 );
			}

			rig.frame( 900 );
			const bool ended = rig.m_timer.state( ) == timer::timer_state_t::finished &&
			                   rig.m_timer.ticks( ) == at + 210 && rig.m_timer.split_count( ) == 2;

			const bool passed = not_elsewhere && started && kept && not_ended && death && ended;
			if( !passed ) {
				std::printf( "  %s: elsewhere=%d started=%d kept=%d not_ended=%d death=%d ended=%d ticks=%d\n",
				             category.m_id, not_elsewhere, started, kept, not_ended, death, ended,
				             rig.m_timer.ticks( ) );
			}

			return passed;
		}

		// every category, played through in miniature: it starts and ends only by its rules on its maps, at the
		// time the levels add up to. two-ended coop_all has its own test (test_fullgame_options).
		bool test_fullgame_categories( ) {
			bool all = true;

			for( const fullgame::category_t& category : fullgame::categories ) {
				if( category.m_end_count != 1 )
					continue;

				fullgame_rig_t rig;

				if( !rig.install( nullptr ) || !rig.m_timer.set_category( category.m_id, true ) )
					return false;

				// every category is played, whatever the ones before did.
				all = plays_through( rig, category ) && all;
			}

			return all;
		}

		struct category_row_t {
			const char*           m_id;
			fullgame::rule_kind_t m_start;
			const char*           m_first_map;
			std::int32_t          m_ticks;
			fullgame::rule_kind_t m_end;
			const char*           m_end_map;
			const char*           m_end_target;
			fullgame::session_t   m_session;
		};

		// one row per category.
		using kind_t    = fullgame::rule_kind_t;
		using session_t = fullgame::session_t;
		constexpr category_row_t category_rows[]{
		    { "sp", kind_t::entity, "sp_a1_intro1", 0, kind_t::entity, "sp_a4_finale4", "@glados", session_t::single_player },
		    { "sp_ch1", kind_t::entity, "sp_a1_intro1", 0, kind_t::end, "sp_a2_intro", nullptr, session_t::single_player },
		    { "sp_ch2", kind_t::load, "sp_a2_laser_intro", 0, kind_t::end, "sp_a2_fizzler_intro", nullptr,
		      session_t::single_player },
		    { "sp_ch3", kind_t::load, "sp_a2_sphere_peek", 0, kind_t::end, "sp_a2_pull_the_rug", nullptr,
		      session_t::single_player },
		    { "sp_ch4", kind_t::load, "sp_a2_column_blocker", 0, kind_t::end, "sp_a2_bts2", nullptr,
		      session_t::single_player },
		    { "sp_ch5", kind_t::load, "sp_a2_bts3", 0, kind_t::end, "sp_a2_core", nullptr, session_t::single_player },
		    { "sp_ch6", kind_t::load, "sp_a3_01", 4666, kind_t::end, "sp_a3_transition01", nullptr,
		      session_t::single_player },
		    { "sp_ch7", kind_t::load, "sp_a3_speed_ramp", 0, kind_t::end, "sp_a3_end", nullptr, session_t::single_player },
		    { "sp_ch8", kind_t::load, "sp_a4_intro", 0, kind_t::end, "sp_a4_jump_polarity", nullptr,
		      session_t::single_player },
		    { "sp_ch9", kind_t::load, "sp_a4_finale1", 0, kind_t::entity, "sp_a4_finale4", "@glados",
		      session_t::single_player },
		    { "coop_amc", kind_t::entity, "mp_coop_start", 0, kind_t::entity, "mp_coop_paint_longjump_intro",
		      "vault-movie_outro", session_t::coop },
		    { "coop_any", kind_t::entity, "mp_coop_start", 0, kind_t::entity, "mp_coop_paint_longjump_intro",
		      "vault-movie_outro", session_t::coop },
		    { "solo", kind_t::entity, "mp_coop_start", 0, kind_t::entity, "mp_coop_paint_longjump_intro",
		      "vault-movie_outro", session_t::splitscreen },
		    { "coop_c1", kind_t::load, "mp_coop_doors", 0, kind_t::end, "mp_coop_teambts", nullptr, session_t::coop },
		    { "coop_c2", kind_t::load, "mp_coop_fling_3", 0, kind_t::end, "mp_coop_fan", nullptr, session_t::coop },
		    { "coop_c3", kind_t::load, "mp_coop_wall_intro", 0, kind_t::end, "mp_coop_wall_5", nullptr, session_t::coop },
		    { "coop_c4", kind_t::load, "mp_coop_tbeam_redirect", 0, kind_t::end, "mp_coop_tbeam_end", nullptr,
		      session_t::coop },
		    { "coop_c5", kind_t::load, "mp_coop_paint_come_along", 0, kind_t::entity, "mp_coop_paint_longjump_intro",
		      "vault-movie_outro", session_t::coop },
		    { "coop_c6", kind_t::load, "mp_coop_separation_1", 0, kind_t::entity, "mp_coop_paint_crazy_box", "movie_outro",
		      session_t::coop },
		    { "solo_c3", kind_t::load, "mp_coop_wall_intro", 0, kind_t::end, "mp_coop_wall_5", nullptr,
		      session_t::splitscreen },
		    { "solo_c5", kind_t::load, "mp_coop_paint_come_along", 0, kind_t::entity, "mp_coop_paint_longjump_intro",
		      "vault-movie_outro", session_t::splitscreen },
		    { "solo_c6", kind_t::load, "mp_coop_separation_1", 0, kind_t::entity, "mp_coop_paint_crazy_box", "movie_outro",
		      session_t::splitscreen },
		};

		// true when the category is in the table as the row says; says what isn't.
		bool matches_row( const category_row_t& row, const fullgame::start_choice_t& new_game ) {
			const fullgame::category_t* category = fullgame::find_category( row.m_id, false );
			if( !category ) {
				std::printf( "  %s missing\n", row.m_id );
				return false;
			}

			const fullgame::rule_t& start = fullgame::start_rule( *category, new_game );
			const fullgame::rule_t& end   = category->m_ends[ 0 ];

			const bool matches = start.m_kind == row.m_start && std::strcmp( start.m_map, row.m_first_map ) == 0 &&
			                     std::strcmp( category->m_first_map, row.m_first_map ) == 0 &&
			                     fullgame::start_ticks( *category, new_game ) == row.m_ticks &&
			                     category->m_end_count == 1 && end.m_kind == row.m_end &&
			                     std::strcmp( end.m_map, row.m_end_map ) == 0 &&
			                     ( !row.m_end_target || std::strcmp( end.m_target_name, row.m_end_target ) == 0 ) &&
			                     category->m_session == row.m_session &&
			                     category->m_coop == ( row.m_session != session_t::single_player );
			if( !matches ) {
				std::printf( "  %s doesn't match the table\n", row.m_id );
				return false;
			}

			return true;
		}

		// two categories start, end and count alike, under different ids.
		bool timed_alike( const char* one, const char* other ) {
			const fullgame::category_t& a = *fullgame::find_category( one, false );
			const fullgame::category_t& b = *fullgame::find_category( other, false );

			return std::strcmp( a.m_first_map, b.m_first_map ) == 0 && a.m_start.m_kind == b.m_start.m_kind &&
			       std::strcmp( a.m_start.m_map, b.m_start.m_map ) == 0 && a.m_end_count == b.m_end_count &&
			       std::strcmp( a.m_ends[ 0 ].m_map, b.m_ends[ 0 ].m_map ) == 0 &&
			       a.m_ends[ 0 ].m_kind == b.m_ends[ 0 ].m_kind && a.m_start_ticks == b.m_start_ticks &&
			       std::strcmp( a.m_id, b.m_id ) != 0;
		}

		// Solo Co-op times exactly like All Main Courses and each course like its coop board.
		bool solo_timed_like_coop( ) {
			bool solo = timed_alike( "solo", "coop_amc" );

			for( int course = 1; course <= 6; ++course ) {
				char solo_id[ 16 ];
				char coop_id[ 16 ];
				std::snprintf( solo_id, sizeof( solo_id ), "solo_c%d", course );
				std::snprintf( coop_id, sizeof( coop_id ), "coop_c%d", course );
				solo = solo && timed_alike( solo_id, coop_id );
			}

			return solo;
		}

		// the full game categories keep their store keys, so PBs carry over.
		bool store_keys_kept( ) {
			const char* const kept_ids[]{ "sp", "coop_amc", "coop_any", "coop_all", "sp_sla" };
			bool              keys = true;

			for( std::size_t index = 0; index < 5; ++index ) {
				char key[ max_store_category ]{ };
				char expected[ max_store_category ]{ };
				fullgame::store_category( fullgame::categories[ index ], key, sizeof( key ) );
				std::snprintf( expected, sizeof( expected ), "fullgame:%s", kept_ids[ index ] );
				keys = keys && std::strcmp( key, expected ) == 0;
			}

			char key[ max_store_category ]{ };
			fullgame::store_category( *fullgame::find_category( "sp_ch3", false ), key, sizeof( key ) );

			return keys && std::strcmp( key, "fullgame:sp_ch3" ) == 0;
		}

		// SLA chapters only with the experimental switch on, menu timed.
		bool sla_chapters_experimental( ) {
			const fullgame::category_t* sla = fullgame::find_category( "sp_sla_ch3", true );

			return !fullgame::find_category( "sp_sla_ch3", false ) && sla && sla->m_menu_timed && sla->m_experimental &&
			       fullgame::find_category( "sp_sla_ch9", true ) &&
			       std::strcmp( sla->m_ends[ 0 ].m_map, "sp_a2_pull_the_rug" ) == 0;
		}

		// every rule is a set the triggers matcher accepts, and every id fits its store key.
		bool rules_valid( std::string& error ) {
			bool valid = true;

			for( const fullgame::category_t& category : fullgame::categories ) {
				valid = valid && triggers::validate( fullgame::rule_set( category.m_start ), error ) &&
				        std::strlen( category.m_id ) + 10 < max_store_category;

				for( std::size_t index = 0; index < category.m_end_count; ++index )
					valid = valid && triggers::validate( fullgame::rule_set( category.m_ends[ index ] ), error );
			}

			for( const fullgame::start_choice_t& choice : fullgame::start_choices )
				valid = valid && triggers::validate( fullgame::rule_set( choice.m_rule ), error );

			return valid;
		}

		// the categories' table, row by row: each category's start and end rules
		// and its start time, so a typo in the table shows here.
		bool test_fullgame_table( ) {
			// each category matches its row.
			const fullgame::start_choice_t& new_game = *fullgame::find_start_choice( "new_game" );

			for( const category_row_t& row : category_rows ) {
				if( !matches_row( row, new_game ) )
					return false;
			}

			// what the rows don't show: solo, store keys, SLA chapters and valid rules.
			const bool  solo      = solo_timed_like_coop( );
			const bool  keys      = store_keys_kept( );
			const bool  sla_holds = sla_chapters_experimental( );
			std::string error;
			const bool  valid = rules_valid( error );

			if( !( solo && keys && sla_holds && valid ) )
				std::printf( "  solo=%d keys=%d sla=%d valid=%d %s\n", solo, keys, sla_holds, valid, error.c_str( ) );

			return solo && keys && sla_holds && valid;
		}

		// each start, in a full game and in a chapter: only its own input starts the run, at its time.
		bool each_start_fires_alone( fullgame_rig_t& rig, Config& config, setting_id_t setting ) {
			struct expected_t {
				const char*  m_id;
				std::int32_t m_ticks;
			};

			constexpr expected_t expected[]{ { "new_game", 0 }, { "container_ride", 16868 }, { "vault", 18980 } };
			bool                 all = true;

			for( const char* category : { "sp", "sp_ch1" } ) {
				for( const expected_t& choice : expected ) {
					const bool picked = config.set_text( setting, choice.m_id ) &&
					                    rig.m_timer.set_category( category, false ) &&
					                    std::strcmp( rig.m_timer.start_choice( ).m_id, choice.m_id ) == 0;

					// a new game from another map; every start input fires in
					// it, the picked one starts the run and the others do nothing.
					rig.load( "sp_a1_intro2", 0 );
					rig.level_end( 10 );
					rig.load( "sp_a1_intro1", 0 );
					bool only_own = true;

					for( const fullgame::start_choice_t& other : fullgame::start_choices ) {
						if( std::strcmp( other.m_id, choice.m_id ) == 0 )
							continue;

						fire( rig, other.m_rule, 20 );
						only_own = only_own && rig.m_timer.state( ) != timer::timer_state_t::running;
					}

					fire( rig, fullgame::find_start_choice( choice.m_id )->m_rule, 50 );
					rig.frame( 110 );

					const bool timed = rig.m_timer.state( ) == timer::timer_state_t::running &&
					                   rig.m_timer.ticks( ) == choice.m_ticks + 60;
					if( !( picked && only_own && timed ) ) {
						std::printf( "  %s %s: picked=%d only_own=%d timed=%d ticks=%d\n", category, choice.m_id,
						             picked, only_own, timed, rig.m_timer.ticks( ) );
						all = false;
					}

					rig.m_timer.set_category( "coop_amc", false );
				}
			}

			return all;
		}

		// how runs begin: the save to load, else the map, and the session.
		bool runs_begin_as_planned( ) {
			// how runs begin: the save to load, else the map, and the session.
			const fullgame::start_choice_t& vault    = *fullgame::find_start_choice( "vault" );
			const fullgame::start_choice_t& new_game = *fullgame::find_start_choice( "New_Game" );
			const fullgame::start_plan_t    saved    = fullgame::start_plan( *fullgame::find_category( "sp", false ), vault );
			const fullgame::start_plan_t    fresh    = fullgame::start_plan( *fullgame::find_category( "sp_ch1", false ), new_game );
			const fullgame::start_plan_t    chapter  = fullgame::start_plan( *fullgame::find_category( "sp_ch3", false ), vault );
			const fullgame::start_plan_t    course   = fullgame::start_plan( *fullgame::find_category( "coop_c3", false ), vault );
			const fullgame::start_plan_t    solo     = fullgame::start_plan( *fullgame::find_category( "solo_c3", false ), new_game );

			// a save or a map to load, and the session to do it in.
			const bool plans =
			    !saved.m_map && std::strcmp( saved.m_save, "p2sr_vault" ) == 0 &&
			    saved.m_session == fullgame::session_t::single_player && !fresh.m_save &&
			    std::strcmp( fresh.m_map, "sp_a1_intro1" ) == 0 && !chapter.m_save &&
			    std::strcmp( chapter.m_map, "sp_a2_sphere_peek" ) == 0 &&
			    std::strcmp( course.m_map, "mp_coop_wall_intro" ) == 0 &&
			    course.m_session == fullgame::session_t::coop && std::strcmp( solo.m_map, "mp_coop_wall_intro" ) == 0 &&
			    solo.m_session == fullgame::session_t::splitscreen &&
			    std::strcmp( fullgame::find_start_choice( "container_ride" )->m_save, "p2sr_containerride" ) == 0 &&
			    !fullgame::find_start_choice( "nope" );

			return plans;
		}

		// single player's three starts: each fires on its own input only, and
		// the run's time begins at 0, 16868 or 18980 ticks; the setting picks
		// one; how each category begins (the map or save, the session).
		bool test_fullgame_starts( ) {
			// the timer's settings in a config.
			Config         config;
			fullgame_rig_t rig;

			if( !rig.install( nullptr, &config ) )
				return false;

			// the start setting is a choice, new game by default.
			const setting_id_t    setting = config.find( fullgame::start_setting );
			const setting_info_t* info    = config.info( setting );
			if( !info || info->m_type != setting_type_t::choice ||
			    info->m_choice_count != fullgame::start_choice_count ||
			    std::strcmp( config.text( setting ), "new_game" ) != 0 )
				return false;

			// each start, in a full game and in a chapter.
			const bool all = each_start_fires_alone( rig, config, setting );

			// chapter 6 begins at Long Fall's 4666 ticks.
			rig.m_timer.set_category( "sp_ch6", false );
			rig.load( "sp_a3_00", 0 );
			rig.level_end( 10 );
			rig.load( "sp_a3_01", 300 );
			const bool chapter_6 = rig.m_timer.state( ) == timer::timer_state_t::running &&
			                       rig.m_timer.ticks( ) == 4666;

			const bool plans = runs_begin_as_planned( );

			if( !( chapter_6 && plans ) )
				std::printf( "  chapter_6=%d plans=%d\n", chapter_6, plans );

			return all && chapter_6 && plans;
		}

		// one run save: started, reset, started from the save again; says which step didn't hold.
		bool save_restarts( fullgame_rig_t& rig, Config& config, const char* id ) {
			const fullgame::start_choice_t& choice = *fullgame::find_start_choice( id );
			config.set_text( config.find( fullgame::start_setting ), id );

			// the save's tick, as a hidden game run had it (level start 19456).
			rig.load( "sp_a1_intro1", 19456 );
			const bool waiting = rig.m_timer.state( ) == timer::timer_state_t::idle && rig.m_timer.ticks( ) == 0;
			fire( rig, choice.m_rule, 19500 );
			rig.frame( 21500 );
			const bool first = rig.m_timer.state( ) == timer::timer_state_t::running &&
			                   rig.m_timer.ticks( ) == choice.m_ticks + 2000;

			// reset, then the old level ends and the save loads again.
			const bool reset = rig.m_timer.reset_run( ) && rig.m_timer.state( ) == timer::timer_state_t::idle &&
			                   rig.m_timer.ticks( ) == 0;
			rig.level_end( 19450 );
			rig.load( "sp_a1_intro1", 19454 );
			rig.frame( 19480 );
			const bool cleared = rig.m_timer.state( ) == timer::timer_state_t::idle && rig.m_timer.ticks( ) == 0 &&
			                     !rig.m_timer.reset_run( );

			// a second run from the save.
			fire( rig, choice.m_rule, 19500 );
			rig.frame( 19560 );
			const bool again = rig.m_timer.state( ) == timer::timer_state_t::running &&
			                   rig.m_timer.ticks( ) == choice.m_ticks + 60 && rig.m_timer.split_count( ) == 0 &&
			                   std::strcmp( rig.m_timer.category( ).m_id, "sp" ) == 0;

			char line[ 64 ];

			const bool loads =
			    fullgame::load_line( choice.m_save, line, sizeof( line ) ) &&
			    std::strcmp( line, ( std::string( "sv_bonus_challenge 0; load " ) + choice.m_save ).c_str( ) ) == 0;
			const bool passed = waiting && first && reset && cleared && again && loads;
			if( !passed ) {
				std::printf( "  %s: waiting=%d first=%d reset=%d cleared=%d again=%d loads=%d ticks=%d\n", id, waiting,
				             first, reset, cleared, again, loads, rig.m_timer.ticks( ) );
			}

			// leave the level for the next save.
			rig.m_timer.reset_run( );
			rig.level_end( 19600 );

			return passed;
		}

		// each run save starts a run at the save's time, again after a reset; the save loads out of challenge
		// mode, so the game's challenge mode timing never starts.
		bool test_fullgame_save_restarts( ) {
			Config         config;
			fullgame_rig_t rig;

			if( !rig.install( nullptr, &config ) ||
			    !config.set_text( config.find( fullgame::category_setting ), "sp" ) )
				return false;

			// both run saves, one after the other.
			bool all = true;

			for( const char* id : { "container_ride", "vault" } )
				all = save_restarts( rig, config, id ) && all;

			// a name that could end the command, or one too long, never loads.
			char small[ 16 ];

			const bool refused = !fullgame::load_line( "a; map x", small, sizeof( small ) ) &&
			                     !fullgame::load_line( "a\"b", small, sizeof( small ) ) &&
			                     !fullgame::load_line( "p2sr_vault", small, sizeof( small ) ) &&
			                     !fullgame::load_line( nullptr, small, sizeof( small ) ) &&
			                     !fullgame::load_line( "", small, sizeof( small ) );
			if( !refused )
				std::printf( "  refused=%d\n", refused );

			return all && refused;
		}

		// a coop guest's own rules don't start a course run; following the
		// host's coop_c3 run takes that category.
		bool test_fullgame_follow_course( ) {
			fullgame_rig_t rig;

			if( !rig.install( nullptr ) )
				return false;

			// as a guest, the course's first map starts nothing.
			rig.m_state.m_coop_role = coop_role_t::guest;
			rig.m_timer.set_category( "coop_c3", false );
			rig.load( "mp_coop_wall_intro", 100 );
			const bool own = rig.m_timer.state( ) == timer::timer_state_t::idle && rig.m_timer.rules_problem( ) != nullptr;

			// the host's run is followed.
			const bool followed = rig.m_timer.follow_start( "coop_c3", 100 ) && rig.m_timer.following( ) &&
			                      std::strcmp( rig.m_timer.category( ).m_id, "coop_c3" ) == 0 &&
			                      rig.m_timer.rules_problem( ) == nullptr;
			rig.frame( 160 );
			const bool counting = rig.m_timer.ticks( ) == 60;

			// the guest's own map end doesn't end the host's run.
			rig.level_end( 200 );
			rig.load( "mp_coop_wall_5", 0 );
			rig.level_end( 50 );
			rig.load( "mp_coop_lobby_3", 0 );
			const bool still = rig.m_timer.state( ) == timer::timer_state_t::running;

			if( !( own && followed && counting && still ) )
				std::printf( "  own=%d followed=%d counting=%d still=%d\n", own, followed, counting, still );

			return own && followed && counting && still;
		}

		// a recording that begins with a level holds its ticks from its first recorded tick, a few ticks after the
		// level start, and the rules time a run by its demos. a hidden game run's: sp_a1_intro1 and sp_a1_intro2 count
		// from ticks 102 and 104, start at 98 and 94, and hold 472 and 388 ticks.
		bool test_fullgame_demo_ticks( ) {
			fullgame_rig_t rig;

			if( !rig.install( nullptr ) )
				return false;

			// the first map's demo begins before the start rule: the run
			// counts from the rule, as the demo's share of the run does.
			rig.load( "sp_a1_intro1", 98 );
			rig.frame( 121 );
			rig.m_timer.expect_level_demo( "intro1" );
			rig.m_events.dispatch( demo_start_event_t{ "intro1", 102 } );
			rig.input( "camera_intro", "TeleportToView", "", 184 );
			rig.level_end( 574 );
			const bool first = rig.m_timer.ticks( ) == ( 472 - ( 184 - 102 ) );

			// the second map's demo has its first tick at 104, 10 ticks after
			// its level start, and it arrives at tick 129. the live time holds
			// still until the level's count catches up.
			rig.load( "sp_a1_intro2", 94 );
			rig.frame( 128 );
			const std::int32_t before = rig.m_timer.ticks( );
			rig.m_timer.expect_level_demo( "intro2" );
			rig.m_events.dispatch( demo_start_event_t{ "intro2", 104 } );
			rig.frame( 129 );
			const bool held = before == 390 + 34 && rig.m_timer.ticks( ) == before;
			rig.frame( 140 );
			const bool counting = rig.m_timer.ticks( ) == 390 + 36;
			// neither another recording nor a duplicate start can discard elapsed play.
			rig.m_events.dispatch( demo_start_event_t{ "later", 310 } );
			rig.m_events.dispatch( demo_start_event_t{ "intro2", 405 } );
			rig.level_end( 492 );
			const bool second = rig.m_timer.ticks( ) == 390 + 388;

			// the split at the map change and the finish in the last level
			// count from their demos too.
			rig.load( "sp_a4_finale4", 90 );
			const bool split = split_is( rig.m_timer, 1, "Portal Carousel", 778 );
			rig.m_timer.expect_level_demo( "finale4" );
			rig.m_events.dispatch( demo_start_event_t{ "finale4", 100 } );
			rig.input( "@glados", "RunScriptCode", "BBPortalPlaced()", 400 );
			const bool finished = rig.m_timer.state( ) == timer::timer_state_t::finished &&
			                      rig.m_timer.ticks( ) == 778 + 300;

			// a demo that starts between levels changes nothing.
			// then no level is running.
			rig.m_events.dispatch( demo_start_event_t{ "menu", 500 } );
			const bool idle = rig.m_timer.ticks( ) == 1078;

			if( !( first && held && counting && second && split && finished && idle ) )
				std::printf( "  first=%d held=%d counting=%d second=%d split=%d finished=%d idle=%d (%d ticks)\n",
				             first, held, counting, second, split, finished, idle,
				             static_cast< int >( rig.m_timer.ticks( ) ) );

			return first && held && counting && second && split && finished && idle;
		}

		// a late first recording, a pending start from the previous level and a recording that arrives
		// after the start input all leave elapsed ticks alone.
		bool test_fullgame_late_demo( ) {
			fullgame_rig_t rig;
			if( !rig.install( nullptr ) )
				return false;

			rig.load( "sp_a1_intro1", 98 );
			rig.m_timer.expect_level_demo( "intro1" );
			rig.input( "camera_intro", "TeleportToView", "", 184 );
			rig.m_events.dispatch( demo_start_event_t{ "intro1", 250 } );
			rig.level_end( 484 );
			const bool first = rig.m_timer.ticks( ) == 300;

			rig.load( "sp_a1_intro2", 10 );
			rig.m_timer.expect_level_demo( "pending" );
			rig.m_events.dispatch( demo_start_event_t{ "other", 80 } );
			rig.level_end( 110 );
			rig.load( "sp_a1_intro2", 20 );
			rig.m_events.dispatch( demo_start_event_t{ "pending", 130 } );
			rig.m_events.dispatch( demo_start_event_t{ "manual", 200 } );
			rig.level_end( 220 );

			return first && rig.m_timer.ticks( ) == 600;
		}

		// the coop level timing events, as the engine bridge fires them.
		void coop_events( fullgame_rig_t& rig, bool available ) {
			rig.m_events.set_available( event_t::coop_level_resume, available );
			rig.m_events.set_available( event_t::coop_level_transition, available );
		}

		// the game resumes at tick, as the coop level events say it.
		void resume( fullgame_rig_t& rig, std::int32_t tick ) {
			rig.frame( tick );
			rig.m_events.dispatch( coop_level_resume_event_t{ rig.m_state.m_map, tick } );
		}

		// adds one status line to the string.
		// paused time counts on sp_a1_wakeup in a single player run, and
		// nowhere else: the rules time the Betsrighter console pause.
		bool test_fullgame_wakeup_pause( ) {
			fullgame_rig_t rig;

			if( !rig.install( nullptr ) )
				return false;

			// a pause on the first map adds nothing: the game's tick holds.
			rig.load( "sp_a1_intro1", 98 );
			rig.input( "camera_intro", "TeleportToView", "", 184 );
			rig.m_state.m_paused = true;
			rig.frame( 200, 0.5f );
			rig.m_state.m_paused = false;
			rig.level_end( 574 );
			const bool intro = rig.m_timer.ticks( ) == 390 && rig.m_timer.wakeup_paused_ticks( ) == 0;

			// on Wakeup three paused frames of a quarter second count: 45
			// ticks, on top of the level's 100.
			rig.load( "sp_a1_wakeup", 100 );
			rig.frame( 150 );
			rig.m_state.m_paused = true;
			rig.frame( 150, 0.25f );
			rig.frame( 150, 0.25f );
			rig.frame( 150, 0.25f );
			rig.m_state.m_paused = false;
			const bool live      = rig.m_timer.ticks( ) == 390 + 50 + 45;
			rig.level_end( 200 );
			const bool wakeup = rig.m_timer.ticks( ) == 390 + 100 + 45 && rig.m_timer.wakeup_paused_ticks( ) == 45;

			// the next map's pause adds nothing again, and the status names
			// the Wakeup ticks for verifiers.
			rig.load( "sp_a2_intro", 90 );
			rig.m_state.m_paused = true;
			rig.frame( 120, 0.5f );
			rig.m_state.m_paused = false;
			rig.frame( 120 );
			const bool        after  = rig.m_timer.ticks( ) == 535 + 30;
			const std::string status = rig.m_timer.status( );
			const bool        shown  = status.find( "45 paused ticks on Wakeup" ) != std::string::npos;

			if( !( intro && live && wakeup && after && shown ) )
				std::printf( "  intro=%d live=%d wakeup=%d after=%d shown=%d (%d ticks)\n", intro, live, wakeup, after,
				             shown, static_cast< int >( rig.m_timer.ticks( ) ) );

			return intro && live && wakeup && after && shown;
		}

		// levels count from their resume, hold at their transition, and stop at a restart.
		bool coop_levels_resume_and_hold( fullgame_rig_t& rig ) {
			// the calibration course: the start input after the resume counts from its tick.
			rig.load( "mp_coop_start", 100 );
			resume( rig, 130 );
			rig.input( "teleport_start", "Enable", "", 150 );
			rig.frame( 210 );
			const bool started = rig.m_timer.coop_rules( ) && rig.m_timer.state( ) == timer::timer_state_t::running &&
			                     rig.m_timer.ticks( ) == 60;

			// the end video holds the time, through the level's end and the load.
			transition( rig, 250 );
			rig.frame( 300 );
			const bool held = rig.m_timer.ticks( ) == 100;
			rig.level_end( 400 );
			rig.m_state.m_loading = true;
			rig.frame( 7, 4.0f );
			std::snprintf( rig.m_state.m_map, sizeof( rig.m_state.m_map ), "mp_coop_doors" );
			rig.m_events.dispatch( map_loaded_event_t{ "mp_coop_doors" } );
			const bool split = split_is( rig.m_timer, 0, "Calibration Course", 100 );

			// the next level resumes before its level start here: it counts from the resume.
			rig.m_state.m_loading = false;
			resume( rig, 40 );
			rig.m_events.dispatch( level_start_event_t{ "mp_coop_doors", 45 } );
			rig.frame( 100 );
			const bool resumed = rig.m_timer.ticks( ) == 160;

			// a restart: the level ends without its transition and stops counting there.
			rig.level_end( 120 );
			const bool restart = rig.m_timer.ticks( ) == 180;
			rig.load( "mp_coop_doors", 10 );
			rig.frame( 15 );
			const bool waiting = rig.m_timer.ticks( ) == 180;
			resume( rig, 20 );
			transition( rig, 60 );
			rig.level_end( 90 );

			const bool passed = started && held && split && resumed && restart && waiting;
			if( !passed )
				std::printf( "  started=%d held=%d split=%d resumed=%d restart=%d waiting=%d\n", started, held, split,
				             resumed, restart, waiting );

			return passed;
		}

		// a coop run timed by the rules: each level counts from its
		// resume to its transition, or to its level end without one, and the
		// start and end inputs still count from their own ticks.
		bool test_fullgame_coop_rules( ) {
			// a host with the coop level events.
			fullgame_rig_t rig;

			if( !rig.install( nullptr ) )
				return false;

			coop_events( rig, true );
			rig.m_state.m_coop_role = coop_role_t::host;
			rig.m_timer.set_category( "coop_amc", false );

			const bool levels = coop_levels_resume_and_hold( rig );

			// the last level: before its resume nothing counts; the outro ends the run on its tick.
			rig.load( "mp_coop_paint_longjump_intro", 50 );
			rig.frame( 80 );
			const bool loaded = rig.m_timer.ticks( ) == 220 && split_is( rig.m_timer, 1, "Doors", 220 );
			resume( rig, 90 );
			rig.input( "vault-movie_outro", "PlayMovieForAllPlayers", "", 190 );
			const bool finished = rig.m_timer.state( ) == timer::timer_state_t::finished &&
			                      rig.m_timer.ticks( ) == 320 && split_is( rig.m_timer, 2, "Vault Entrance", 320 );

			// the status doesn't call these times inexact.
			const std::string status = rig.m_timer.status( );
			const bool        exact  = status.find( "aren't exact" ) == std::string::npos;

			if( !( loaded && finished && exact ) )
				std::printf( "  loaded=%d finished=%d exact=%d (%d ticks)\n", loaded, finished, exact,
				             static_cast< int >( rig.m_timer.ticks( ) ) );

			return levels && loaded && finished && exact;
		}

		// a course's load rule starts the run at its first map's resume, not
		// at its level start.
		bool test_fullgame_coop_course_start( ) {
			fullgame_rig_t rig;

			if( !rig.install( nullptr ) )
				return false;

			coop_events( rig, true );
			rig.m_state.m_coop_role = coop_role_t::host;
			rig.m_timer.set_category( "coop_c1", false );

			// another map's resume starts nothing.
			rig.load( "mp_coop_lobby_3", 0 );
			resume( rig, 10 );
			rig.level_end( 20 );
			const bool elsewhere = rig.m_timer.state( ) == timer::timer_state_t::idle;

			// the course's first map: idle until its resume.
			rig.load( "mp_coop_doors", 100 );
			rig.frame( 120 );
			const bool idle = rig.m_timer.state( ) == timer::timer_state_t::idle;
			resume( rig, 130 );
			rig.frame( 190 );
			const bool started = rig.m_timer.state( ) == timer::timer_state_t::running && rig.m_timer.ticks( ) == 60;

			if( !( elsewhere && idle && started ) )
				std::printf( "  elsewhere=%d idle=%d started=%d (%d ticks)\n", elsewhere, idle, started,
				             static_cast< int >( rig.m_timer.ticks( ) ) );

			return elsewhere && idle && started;
		}

		// without the coop level timing events, a coop level counts from its start to its end as before, and
		// p2sr_status says the times aren't the rules'. A followed run holds its time from the guest's own transition
		// until the host's split.
		bool test_fullgame_coop_fallback( ) {
			fullgame_rig_t rig;

			if( !rig.install( nullptr ) )
				return false;

			// a host without the events: levels count from start to end.
			rig.m_state.m_coop_role = coop_role_t::host;
			rig.m_timer.set_category( "coop_c1", false );

			rig.load( "mp_coop_doors", 100 );
			resume( rig, 130 );
			rig.frame( 160 );
			const bool started = !rig.m_timer.coop_rules( ) && rig.m_timer.state( ) == timer::timer_state_t::running &&
			                     rig.m_timer.ticks( ) == 60;
			transition( rig, 200 );
			rig.level_end( 300 );
			const bool counted = rig.m_timer.ticks( ) == 200;

			// the status says so.
			const std::string status = rig.m_timer.status( );
			const bool        said   = status.find( "coop times aren't exact to the rules" ) != std::string::npos;

			// a guest following the host: the host's count, held at the transition.
			fullgame_rig_t guest;

			if( !guest.install( nullptr ) )
				return false;

			coop_events( guest, true );
			guest.m_state.m_coop_role = coop_role_t::guest;
			guest.load( "mp_coop_doors", 100 );
			const bool followed = guest.m_timer.follow_start( "coop_c1", 100 ) &&
			                      guest.m_timer.follow_level( 0, 110, "mp_coop_doors" );
			resume( guest, 110 );
			transition( guest, 200 );
			guest.frame( 260 );
			const bool held = guest.m_timer.ticks( ) == 90;
			guest.m_timer.follow_level( 0, 110, "mp_coop_doors" );
			guest.frame( 270 );
			const bool still = guest.m_timer.ticks( ) == 90;
			guest.level_end( 300 );
			const bool split = guest.m_timer.follow_split( "Doors", 95 ) && guest.m_timer.ticks( ) == 95;

			if( !( started && counted && said && followed && held && still && split ) )
				std::printf( "  started=%d counted=%d said=%d followed=%d held=%d still=%d split=%d\n", started,
				             counted, said, followed, held, still, split );

			return started && counted && said && followed && held && still && split;
		}

		// a coop guest in a level of the host's run, whose end it saw at tick 200, 90 ticks in.
		bool follow_to_end( fullgame_rig_t& guest, const char* map ) {
			if( !guest.install( nullptr ) )
				return false;

			coop_events( guest, true );
			guest.m_state.m_coop_role = coop_role_t::guest;
			guest.load( map, 100 );
			const bool follows = guest.m_timer.follow_start( "coop_c1", 100 ) && guest.m_timer.follow_level( 0, 110, map );
			resume( guest, 110 );
			transition( guest, 200 );

			return follows;
		}

		// the host's game loads on, and the guest's own level ends some time after that.
		void host_loads_on( fullgame_rig_t& guest ) {
			guest.m_state.m_loading = true;
			guest.frame( 260 );
			guest.level_end( 300 );
		}

		// the host starts to load: a followed level's time stands, whenever the guest's own game leaves it.
		bool test_fullgame_follow_host_load( ) {
			fullgame_rig_t guest;

			if( !guest.install( nullptr ) )
				return false;

			coop_events( guest, true );
			guest.m_state.m_coop_role = coop_role_t::guest;
			guest.load( "mp_coop_doors", 100 );
			guest.m_timer.follow_start( "coop_c1", 100 );
			resume( guest, 110 );
			guest.frame( 200 );
			host_loads_on( guest );

			return guest.m_timer.ticks( ) == 100 && guest.m_timer.history( ).m_visits.back( ).m_ticks == 100;
		}

		// the host is gone before it said that the run is over. it is, once the last level led on.
		bool test_fullgame_follow_lost( ) {
			fullgame_rig_t finished;
			bool           passed = follow_to_end( finished, "mp_coop_teambts" );
			host_loads_on( finished );
			finished.m_timer.follow_lost( );
			passed = passed && finished.m_timer.state( ) == timer::timer_state_t::finished &&
			         finished.m_timer.ticks( ) == 90 && finished.m_timer.split_count( ) == 1;

			// also when the guest is in the hub already.
			fullgame_rig_t hub;
			passed = follow_to_end( hub, "mp_coop_teambts" ) && passed;
			host_loads_on( hub );
			hub.load( "mp_coop_lobby_3", 20 );
			hub.frame( 80 );
			hub.m_timer.follow_lost( );
			passed = passed && hub.m_timer.state( ) == timer::timer_state_t::finished && hub.m_timer.ticks( ) == 90;

			// a host who left in the end video, and one who left after another level.
			fullgame_rig_t in_video;
			passed = follow_to_end( in_video, "mp_coop_teambts" ) && passed;
			in_video.level_end( 300 );
			in_video.m_timer.follow_lost( );
			passed = passed && in_video.m_timer.state( ) == timer::timer_state_t::idle;

			fullgame_rig_t earlier;
			passed = follow_to_end( earlier, "mp_coop_doors" ) && passed;
			host_loads_on( earlier );
			earlier.m_timer.follow_lost( );

			return passed && earlier.m_timer.state( ) == timer::timer_state_t::idle;
		}

		// the setup has that Betsrighter and Fly.
		bool setup_is( const fullgame::chapter_setup_t& setup, bool betsrighter, bool fly ) {
			return setup.m_betsrighter == betsrighter && setup.m_fly == fly;
		}

		// which chapters get which setups, and the store key of each
		// variant.
		bool test_chapter_setups( ) {
			// chapters 2 to 8 get the Betsrighter setup.
			bool chapters = true;

			for( const char* id :
			     { "sp_ch2", "sp_ch3", "sp_ch4", "sp_ch5", "sp_ch6", "sp_ch7", "sp_ch8", "sp_sla_ch2" } )
				chapters = chapters && any_category( id ) &&
				           setup_is( fullgame::chapter_setup( *any_category( id ), true, true ), true, false );

			// chapter 9 can fly too; everything else gets nothing.
			const bool nine =
			    setup_is( fullgame::chapter_setup( *any_category( "sp_ch9" ), true, true ), true, true ) &&
			    setup_is( fullgame::chapter_setup( *any_category( "sp_ch9" ), false, true ), false, true );
			const bool none =
			    setup_is( fullgame::chapter_setup( *any_category( "sp" ), true, true ), false, false ) &&
			    setup_is( fullgame::chapter_setup( *any_category( "sp_ch1" ), true, true ), false, false ) &&
			    setup_is( fullgame::chapter_setup( *any_category( "coop_c1" ), true, true ), false, false ) &&
			    setup_is( fullgame::chapter_setup( *any_category( "sp_ch3" ), false, false ), false, false );

			// each variant has its own store key.
			char plain[ max_store_category ]{ };
			char bets[ max_store_category ]{ };
			char both[ max_store_category ]{ };
			fullgame::store_category( *any_category( "sp_ch3" ), plain, sizeof( plain ) );
			fullgame::store_category( *any_category( "sp_ch3" ), bets, sizeof( bets ), { true, false } );
			fullgame::store_category( *any_category( "sp_ch9" ), both, sizeof( both ), { true, true } );
			const bool keys = std::strcmp( plain, "fullgame:sp_ch3" ) == 0 &&
			                  std::strcmp( bets, "fullgame:sp_ch3_bets" ) == 0 &&
			                  std::strcmp( both, "fullgame:sp_ch9_bets_fly" ) == 0;

			return chapters && nine && none && keys;
		}

		// records each setup the timer hands the player.
		bool take_setup( void* context, const fullgame::chapter_setup_t& setup, const char*& ) {
			static_cast< std::vector< fullgame::chapter_setup_t >* >( context )->push_back( setup );
			return true;
		}

		// the setups go to the player when the chapter's first map's
		// level starts with no run going, once per load, never mid-run and
		// never in a full game run; the run is stored under its variant.
		bool test_chapter_setup_timer( ) {
			// a timer that hands its setups to a list.
			const TempFolder                         folder{ "fullgame_setups" };
			Config                                   config;
			std::vector< fullgame::chapter_setup_t > given;

			fullgame_rig_t rig;

			if( !config.load( folder.path( ) ) || !rig.m_store.open( folder.path( ) ) )
				return false;

			fullgame::fullgame_sources_t sources{ &rig.m_events, &rig.m_store, &config, &fixed_clock };
			sources.m_give_setup = &take_setup;

			sources.m_give_context          = &given;
			rig.m_state.m_interval_per_tick = default_interval_per_tick;

			if( !rig.m_timer.install( sources ) ||
			    !config.set_text( config.find( fullgame::category_setting ), "sp_ch3" ) )
				return false;

			rig.m_timer.set_enabled( true );

			// the chapter's first map: given once, when the player spawns there
			// (a tick after the level starts, which sets its damage afresh).
			rig.load( "sp_a2_sphere_peek", 100 );
			const bool waits = given.empty( );
			rig.m_events.dispatch( player_spawn_event_t{ 0, 101 } );
			rig.m_events.dispatch( player_spawn_event_t{ 0, 102 } );
			const bool first = waits && given.size( ) == 1 && given[ 0 ].m_betsrighter && !given[ 0 ].m_fly;
			rig.m_timer.start( 100 );

			// a death in a running run reloads the map: nothing more.
			rig.load( "sp_a2_sphere_peek", 400 );
			rig.m_events.dispatch( player_spawn_event_t{ 0, 401 } );
			rig.load( "sp_a2_ricochet", 900 );
			const bool once = given.size( ) == 1 && rig.m_timer.run_setup( ).m_betsrighter;

			// the stored attempt carries the variant.
			rig.m_timer.reset_run( );
			chamber_stats_t stats{ };
			const bool      stored = rig.flush( folder.path( ) ) &&
			                    rig.m_store.chamber( "sp_a2_sphere_peek", "fullgame:sp_ch3_bets", stats ) &&
			                    stats.m_attempts == 1;

			// switched off: nothing is given, and the next run is the plain one.
			config.set_toggle( config.find( fullgame::betsrighter_setting ), false );
			rig.load( "sp_a2_sphere_peek", 1200 );
			rig.m_events.dispatch( player_spawn_event_t{ 0, 1201 } );
			const bool off = given.size( ) == 1 && !rig.m_timer.setup( ).any( );

			// a full game run never gets them.
			config.set_toggle( config.find( fullgame::betsrighter_setting ), true );
			config.set_text( config.find( fullgame::category_setting ), "sp" );
			rig.load( "sp_a1_intro1", 1500 );
			rig.m_events.dispatch( player_spawn_event_t{ 0, 1501 } );

			return first && once && stored && off && given.size( ) == 1;
		}

		// the player spawns on the chapter's first map, and the run that began there ends again.
		void visit_first_map( fullgame_rig_t& rig ) {
			rig.load( "sp_a2_sphere_peek", 100 );
			rig.m_events.dispatch( player_spawn_event_t{ 0, 101 } );
			rig.level_end( 200 );
			rig.m_timer.reset_run( );
		}

		// neither an attempt at a chapter's first chamber nor a demo of it gets the setups. a run right after them does.
		bool test_chapter_setup_only_runs( ) {
			std::vector< fullgame::chapter_setup_t > given;
			fullgame_rig_t                           rig;

			fullgame::fullgame_sources_t sources{ &rig.m_events, nullptr, nullptr, &fixed_clock };
			sources.m_state        = &rig.m_state;
			sources.m_give_setup   = &take_setup;
			sources.m_give_context = &given;

			if( !rig.m_timer.install( sources ) || !rig.m_timer.set_category( "sp_ch3", false ) )
				return false;

			rig.m_state.m_challenge_mode = true;
			visit_first_map( rig );
			const bool attempt = given.empty( );

			rig.m_state.m_challenge_mode = false;
			rig.m_state.m_demo_playback  = true;
			visit_first_map( rig );
			const bool demo = given.empty( );

			rig.m_state.m_demo_playback = false;
			visit_first_map( rig );
			const bool run = given.size( ) == 1 && given[ 0 ].m_betsrighter;

			return attempt && demo && run;
		}

		// a chapter's first map, up to the player's spawn or past it.
		void begin_chapter( fullgame_rig_t& rig, const char* map, bool spawn ) {
			rig.m_timer.reset_run( );
			rig.load( map, 100 );

			if( spawn )
				rig.m_events.dispatch( player_spawn_event_t{ 0, 101 } );
		}

		// does a demo that opens now say this of the two setups?
		bool setups_say( const fullgame_rig_t& rig, const char* betsrighter, const char* fly ) {
			states_t   states = states_of( rig.m_timer );
			const bool said   = states[ "fullgame_chapter_betsrighter" ] == betsrighter &&
			                  states[ "fullgame_chapter_fly" ] == fly;

			if( !said )
				std::printf( "  %s, %s\n", states[ "fullgame_chapter_betsrighter" ].c_str( ),
				             states[ "fullgame_chapter_fly" ].c_str( ) );

			return said;
		}

		bool refuse_setup( void*, const fullgame::chapter_setup_t&, const char*& ) {
			return false;
		}

		// a demo tells what the player got from what is chosen, whenever its file opens.
		bool test_chapter_setup_reports( ) {
			const TempFolder                         folder{ "fullgame_setup_reports" };
			Config                                   config;
			std::vector< fullgame::chapter_setup_t > given;
			fullgame_rig_t                           rig;

			fullgame::fullgame_sources_t sources{ &rig.m_events, nullptr, &config, &fixed_clock };
			sources.m_give_setup   = &take_setup;
			sources.m_give_context = &given;

			if( !config.load( folder.path( ) ) || !rig.m_timer.install( sources ) )
				return false;

			const setting_id_t category    = config.find( fullgame::category_setting );
			const setting_id_t betsrighter = config.find( fullgame::betsrighter_setting );
			const setting_id_t fly         = config.find( fullgame::fly_setting );

			// chapter 3, before the spawn and after it.
			rig.m_timer.set_enabled( true );
			config.set_text( category, "sp_ch3" );
			begin_chapter( rig, "sp_a2_sphere_peek", false );
			const bool requested = setups_say( rig, "requested chosen=on", "off chosen=off" );
			rig.m_events.dispatch( player_spawn_event_t{ 0, 101 } );
			const bool applied = setups_say( rig, "applied chosen=on", "off chosen=off" );

			// another choice later doesn't change what the run got. the next one gets nothing.
			rig.m_timer.start( 102 );
			config.set_toggle( betsrighter, false );
			const bool kept = setups_say( rig, "applied chosen=off", "off chosen=off" );
			begin_chapter( rig, "sp_a2_sphere_peek", true );
			const bool cleared = setups_say( rig, "off chosen=off", "off chosen=off" );

			// chapter 9 with neither, fly alone and both.
			config.set_text( category, "sp_ch9" );
			config.set_toggle( fly, false );
			begin_chapter( rig, "sp_a4_finale1", true );
			const bool neither = setups_say( rig, "off chosen=off", "off chosen=off" );

			config.set_toggle( fly, true );
			begin_chapter( rig, "sp_a4_finale1", true );
			const bool alone = setups_say( rig, "off chosen=off", "applied chosen=on" );

			config.set_toggle( betsrighter, true );
			begin_chapter( rig, "sp_a4_finale1", true );
			const bool both = setups_say( rig, "applied chosen=on", "applied chosen=on" );

			// a new game that the timer only sees as the old run's end gets nothing.
			rig.m_timer.start( 102 );
			rig.load( "sp_a4_finale2", 200 );
			rig.load( "sp_a4_finale1", 300 );
			const bool new_game = setups_say( rig, "not_given chosen=on", "not_given chosen=on" );

			// the same choices, and the game refuses them or can't be asked.
			sources.m_give_setup = &refuse_setup;
			rig.m_timer.install( sources );
			begin_chapter( rig, "sp_a4_finale1", true );
			const bool refused = setups_say( rig, "failed chosen=on", "failed chosen=on" );

			sources.m_give_setup = nullptr;
			rig.m_timer.install( sources );
			config.set_toggle( betsrighter, false );
			begin_chapter( rig, "sp_a4_finale1", true );
			const bool missing = setups_say( rig, "off chosen=off", "failed chosen=on" );

			rig.m_timer.remove( );

			return requested && applied && kept && cleared && neither && alone && both && new_game && refused && missing;
		}

		constexpr test_t tests[]{
		    { "fullgame chapter setups", test_chapter_setups },
		    { "fullgame chapter setup reports", test_chapter_setup_reports },
		    { "fullgame chapter setup timer", test_chapter_setup_timer },
		    { "fullgame chapter setup only for runs", test_chapter_setup_only_runs },
		    { "fullgame coop rules", test_fullgame_coop_rules },
		    { "fullgame coop course start", test_fullgame_coop_course_start },
		    { "fullgame coop fallback", test_fullgame_coop_fallback },
		    { "fullgame demo ticks", test_fullgame_demo_ticks },
		    { "fullgame late demo", test_fullgame_late_demo },
		    { "fullgame wakeup pause", test_fullgame_wakeup_pause },
		    { "fullgame categories", test_fullgame_categories },
		    { "fullgame table", test_fullgame_table },
		    { "fullgame starts", test_fullgame_starts },
		    { "fullgame save restarts", test_fullgame_save_restarts },
		    { "fullgame follow course", test_fullgame_follow_course },
		    { "fullgame follow the host's load", test_fullgame_follow_host_load },
		    { "fullgame follow a lost host", test_fullgame_follow_lost },
		};
	}

	const add_tests_t add{ tests };
}

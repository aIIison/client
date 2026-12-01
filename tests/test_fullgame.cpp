#include "config.h"
#include "events.h"
#include "fullgame/fullgame.h"
#include "store.h"
#include "test_support.h"
#include "tests.h"

#include <cstdio>
#include <cstring>
#include <string>

namespace p2sr::tests {
	namespace {
		// drives a fullgame Timer with the event sequences the engine bridge
		// fires in a run: loads, level starts and ends, entity inputs, frames.
		struct rig_t {
			Events          m_events;
			Store           m_store;
			fullgame::Timer m_timer;
			game_state_t    m_state{ };
			std::uint64_t   m_frame{ };

			static std::int64_t fixed_clock( ) {
				return 1700000000;
			}

			bool install( const char* folder, Config* config = nullptr ) {
				m_state.m_interval_per_tick = 1.0f / 60.0f;
				return ( !folder || m_store.open( folder ) ) && m_timer.install( { &m_events, folder ? &m_store : nullptr, config, &fixed_clock } );
			}

			// a frame at this tick; frame time only counts between levels.
			void frame( std::int32_t tick, float frame_time = 1.0f / 60.0f ) {
				m_state.m_tick = tick;
				m_events.dispatch( frame_event_t{ ++m_frame, frame_time, &m_state } );
			}

			// a map loads (with frames on the loading screen that must not
			// count), then its level starts at tick.
			void load( const char* map, std::int32_t tick ) {
				m_state.m_loading = true;
				frame( 7, 4.0f );
				std::snprintf( m_state.m_map, sizeof( m_state.m_map ), "%s", map );
				m_events.dispatch( map_loaded_event_t{ map } );
				frame( 3, 2.0f );
				m_state.m_loading = false;
				m_events.dispatch( level_start_event_t{ map, tick } );
				frame( tick );
			}

			void level_end( std::int32_t tick ) {
				frame( tick );
				m_events.dispatch( level_end_event_t{ m_state.m_map, tick } );
			}

			void input( const char* target, const char* input, const char* parameter, std::int32_t tick ) {
				frame( tick );
				m_events.dispatch( entity_input_event_t{ target, "logic_relay", input, parameter, tick } );
			}

			// the store's writes land on its worker; reopening waits for them.
			bool flush( const char* folder ) {
				m_store.close( );
				return m_store.open( folder );
			}
		};

		bool split_is( const fullgame::Timer& timer, std::size_t index, const char* name, std::int32_t ticks ) {
			return index < timer.split_count( ) && std::strcmp( timer.splits( )[ index ].m_split.m_name, name ) == 0 && timer.splits( )[ index ].m_split.m_ticks == ticks;
		}

		bool test_fullgame_names( ) {
			char key[ max_store_category ]{ };
			fullgame::store_category( fullgame::categories[ 0 ], key, sizeof( key ) );

			char name[ max_store_split_name ]{ };
			fullgame::map_split_name( "sp_a1_intro1", name, sizeof( name ) );
			const bool chamber = std::strcmp( name, "Container Ride" ) == 0;
			fullgame::map_split_name( "sp_a3_00", name, sizeof( name ) );
			const bool transition = std::strcmp( name, "Long Fall" ) == 0;
			fullgame::map_split_name( "workshop/123/thing", name, sizeof( name ) );
			const bool unknown = std::strcmp( name, "workshop/123/thing" ) == 0;
			fullgame::chapter_split_name( 9, false, "sp_a4_finale1", name, sizeof( name ) );
			const bool chapter = std::strcmp( name, "The Part Where He Kills You" ) == 0;
			fullgame::chapter_split_name( 0, true, "mp_coop_start", name, sizeof( name ) );
			const bool no_chapter = std::strcmp( name, "Calibration Course" ) == 0;

			timer::live_split_t splits[ 2 ]{ };
			std::snprintf( splits[ 0 ].m_split.m_name, sizeof( splits[ 0 ].m_split.m_name ), "Hub" );
			std::snprintf( splits[ 1 ].m_split.m_name, sizeof( splits[ 1 ].m_split.m_name ), "Hub (2)" );
			fullgame::unique_split_name( splits, 2, "Hub", name, sizeof( name ) );
			const bool third = std::strcmp( name, "Hub (3)" ) == 0;
			fullgame::unique_split_name( splits, 2, "Doors", name, sizeof( name ) );
			const bool fresh = std::strcmp( name, "Doors" ) == 0;

			// every category's rules are sets the triggers matcher accepts.
			bool        valid = true;
			std::string error;
			for( const fullgame::category_t& category : fullgame::categories ) {
				valid = valid && triggers::validate( fullgame::rule_set( category.m_start ), error );
				for( std::size_t index = 0; index < category.m_end_count; ++index )
					valid = valid && triggers::validate( fullgame::rule_set( category.m_ends[ index ] ), error );
			}

			return std::strcmp( key, "fullgame:sp" ) == 0 && fullgame::find_category( "SP", false ) == &fullgame::categories[ 0 ] && !fullgame::find_category( "sp_sla", false ) &&
			       fullgame::find_category( "sp_sla", true ) && !fullgame::find_category( "speedy", true ) && !fullgame::find_category( nullptr, true ) &&
			       fullgame::map_chapter( "sp_a1_intro1" ) == 1 && fullgame::map_chapter( "sp_a3_00" ) == 6 && fullgame::map_chapter( "mp_coop_lobby_3" ) == 0 &&
			       fullgame::map_chapter( "mp_coop_paint_crazy_box" ) == 6 && chamber && transition && unknown && chapter && no_chapter && third && fresh && valid;
		}

		// a whole single player run in miniature: the start input, map
		// changes with loads between them, a pause, a death, the moon shot.
		bool test_fullgame_run( ) {
			TempFolder folder{ "fullgame" };
			rig_t      rig;
			if( !rig.install( folder.path( ) ) )
				return false;

			// the level runs before the player gets control; that isn't timed.
			rig.load( "sp_a1_intro1", 100 );
			rig.frame( 150 );
			const bool waiting = rig.m_timer.state( ) == timer::timer_state_t::idle && rig.m_timer.ticks( ) == 0;
			rig.input( "camera_intro", "TeleportToView", "", 200 );
			rig.frame( 260 );
			const bool running = rig.m_timer.state( ) == timer::timer_state_t::running && rig.m_timer.ticks( ) == 60;

			// the map change: 100 ticks in the first map, then the load adds nothing.
			rig.level_end( 300 );
			rig.load( "sp_a1_intro2", 1000 );
			const bool split = rig.m_timer.ticks( ) == 100 && rig.m_timer.split_count( ) == 1 && split_is( rig.m_timer, 0, "Container Ride", 100 );

			// paused: the tick stands still, so does the time.
			rig.m_state.m_paused = true;
			rig.frame( 1030 );
			rig.frame( 1030, 5.0f );
			rig.m_state.m_paused = false;
			const bool paused    = rig.m_timer.ticks( ) == 130;

			// a death loads the autosave of the same map: no split, the load is free.
			rig.level_end( 1050 );
			rig.load( "sp_a1_intro2", 900 );
			rig.frame( 950 );
			const bool death = rig.m_timer.ticks( ) == 200 && rig.m_timer.split_count( ) == 1;

			// the last map, then the moon.
			rig.level_end( 960 );
			rig.load( "sp_a4_finale4", 0 );
			rig.input( "@glados", "RunScriptCode", "SomethingElse()", 50 );
			const bool other_input = rig.m_timer.state( ) == timer::timer_state_t::running;
			rig.input( "@glados", "RunScriptCode", "BBPortalPlaced()", 90 );
			const bool finished = rig.m_timer.state( ) == timer::timer_state_t::finished && rig.m_timer.ticks( ) == 300 && rig.m_timer.split_count( ) == 3 &&
			                      split_is( rig.m_timer, 1, "Portal Carousel", 210 ) && rig.m_timer.splits( )[ 1 ].m_segment == 110 && split_is( rig.m_timer, 2, "Finale 4", 300 );
			if( !waiting || !running || !split || !paused || !death || !other_input || !finished || !rig.flush( folder.path( ) ) )
				return false;

			// the next run compares with that PB; a new game resets it.
			rig.load( "sp_a1_intro1", 0 );
			rig.input( "camera_intro", "TeleportToView", "", 10 );
			const bool compared = rig.m_timer.pb_ticks( ) == 300;
			rig.level_end( 60 );
			rig.load( "sp_a1_intro2", 0 );
			const bool ahead = split_is( rig.m_timer, 0, "Container Ride", 50 ) && rig.m_timer.splits( )[ 0 ].m_pb_delta == -50 && rig.m_timer.splits( )[ 0 ].m_new_gold;
			rig.level_end( 20 );
			rig.load( "sp_a1_intro1", 0 );
			rig.input( "camera_intro", "TeleportToView", "", 5 );
			const bool restarted = rig.m_timer.state( ) == timer::timer_state_t::running && rig.m_timer.split_count( ) == 0 && rig.m_timer.ticks( ) == 0;
			if( !compared || !ahead || !restarted || !rig.flush( folder.path( ) ) )
				return false;

			chamber_stats_t   stats{ };
			split_t           golds[ max_store_splits ]{ };
			const std::size_t gold_count = rig.m_store.gold_splits( "sp_a1_intro1", "fullgame:sp", golds, max_store_splits );
			return rig.m_store.chamber( "sp_a1_intro1", "fullgame:sp", stats ) && stats.m_attempts == 2 && stats.m_finished == 1 && stats.m_pb_ticks == 300 &&
			       gold_count == 3 && timer::find_split( golds, gold_count, "Container Ride" )->m_ticks == 50;
		}

		// what a mod sees of the fullgame timer (#169): its start, map splits
		// (never trigger splits), the finish and a reset, as text.
		bool test_fullgame_events( ) {
			rig_t       rig;
			std::string seen;
			if( !rig.install( nullptr ) )
				return false;

			struct context_t {
				std::string* m_seen;
			} context{ &seen };
			rig.m_events.add_listener< timer_start_event_t >(
			    []( void* context, const timer_start_event_t& event ) {
				    char line[ 128 ];
				    std::snprintf( line, sizeof( line ), "start %d %s %s %d;", static_cast< int >( event.m_timer ), event.m_map, event.m_category, event.m_tick );
				    *static_cast< context_t* >( context )->m_seen += line;
			    },
			    &context );
			rig.m_events.add_listener< timer_split_event_t >(
			    []( void* context, const timer_split_event_t& event ) {
				    char line[ 128 ];
				    std::snprintf( line, sizeof( line ), "split %d %s %d %d %d %d;", static_cast< int >( event.m_timer ), event.m_name, event.m_index, event.m_ticks, event.m_segment,
				                   event.m_trigger ? 1 : 0 );
				    *static_cast< context_t* >( context )->m_seen += line;
			    },
			    &context );
			rig.m_events.add_listener< timer_reset_event_t >(
			    []( void* context, const timer_reset_event_t& event ) {
				    char line[ 64 ];
				    std::snprintf( line, sizeof( line ), "reset %d %d;", static_cast< int >( event.m_timer ), event.m_ticks );
				    *static_cast< context_t* >( context )->m_seen += line;
			    },
			    &context );
			rig.m_events.add_listener< timer_finish_event_t >(
			    []( void* context, const timer_finish_event_t& event ) {
				    char line[ 64 ];
				    std::snprintf( line, sizeof( line ), "finish %d %d %.2f;", static_cast< int >( event.m_timer ), event.m_ticks, event.m_seconds );
				    *static_cast< context_t* >( context )->m_seen += line;
			    },
			    &context );

			rig.load( "sp_a1_intro1", 100 );
			rig.input( "camera_intro", "TeleportToView", "", 200 );
			rig.level_end( 300 );
			rig.load( "sp_a1_intro2", 1000 );
			rig.level_end( 1050 );
			rig.load( "sp_a4_finale4", 0 );
			rig.input( "@glados", "RunScriptCode", "BBPortalPlaced()", 90 );

			// a new run, then a category change resets it.
			rig.load( "sp_a1_intro1", 0 );
			rig.input( "camera_intro", "TeleportToView", "", 10 );
			rig.frame( 70 );
			rig.m_timer.set_category( "coop_amc", false );

			const char* expected = "start 1 sp_a1_intro1 fullgame:sp 200;split 1 Container Ride 0 100 100 0;split 1 Portal Carousel 1 150 50 0;split 1 Finale 4 2 240 90 0;"
			                       "finish 1 240 4.00;start 1 sp_a1_intro1 fullgame:sp 10;reset 1 60;";
			if( seen != expected ) {
				std::printf( "  saw %s\n", seen.c_str( ) );
				return false;
			}
			return true;
		}

		// per-chapter splits, loads counted without load removal, the timed
		// menu of the SLA category, coop's two endings, and the switches.
		bool test_fullgame_options( ) {
			rig_t rig;
			if( !rig.install( nullptr ) )
				return false;

			// chapters: no split inside chapter 1, one when chapter 2 begins.
			rig.m_timer.set_chapter_splits( true );
			rig.load( "sp_a1_intro1", 0 );
			rig.input( "camera_intro", "TeleportToView", "", 0 );
			rig.level_end( 100 );
			rig.load( "sp_a2_intro", 0 );
			const bool same_chapter = rig.m_timer.split_count( ) == 0;
			rig.level_end( 100 );

			// without load removal the frames between the levels count: the
			// loading frames' 4 s and 2 s and the first frame's 1/60 s.
			rig.m_timer.set_load_removal( false );
			rig.load( "sp_a2_laser_intro", 0 );
			const bool chapter = split_is( rig.m_timer, 0, "The Courtesy Call", 200 + 240 ) && rig.m_timer.ticks( ) == 200 + 361;
			rig.m_timer.set_load_removal( true );
			rig.m_timer.set_chapter_splits( false );

			// a category change ends the run as a reset; experimental ones need the switch.
			const bool sla_locked = !rig.m_timer.set_category( "sp_sla", false ) && rig.m_timer.state( ) == timer::timer_state_t::running;
			const bool sla        = rig.m_timer.set_category( "sp_sla", true ) && rig.m_timer.state( ) == timer::timer_state_t::idle;

			// SLA: the menu counts, loads still don't.
			rig.load( "sp_a1_intro1", 0 );
			rig.input( "camera_intro", "TeleportToView", "", 0 );
			rig.level_end( 60 );
			rig.m_state.m_map[ 0 ] = '\0';
			rig.frame( 0, 1.0f );
			rig.frame( 0, 1.0f );
			rig.load( "sp_a1_intro1", 0 );
			const bool menu = rig.m_timer.ticks( ) == 60 + 120;

			// coop, all courses: course 5's outro alone doesn't end the run.
			rig.m_state.m_coop_role = coop_role_t::host;
			const bool coop         = rig.m_timer.set_category( "coop_all", false );
			rig.load( "mp_coop_start", 0 );
			rig.input( "teleport_start", "Enable", "", 10 );
			rig.level_end( 110 );
			rig.load( "mp_coop_paint_longjump_intro", 0 );
			rig.input( "vault-movie_outro", "PlayMovieForAllPlayers", "", 100 );
			const bool course_5 = rig.m_timer.state( ) == timer::timer_state_t::running && rig.m_timer.split_count( ) == 1 && split_is( rig.m_timer, 0, "Calibration Course", 100 );
			rig.level_end( 150 );
			rig.load( "mp_coop_lobby_3", 0 );
			rig.level_end( 10 );
			rig.load( "mp_coop_paint_crazy_box", 0 );
			rig.input( "movie_outro", "PlayMovieForAllPlayers", "", 40 );
			const bool course_6 = rig.m_timer.state( ) == timer::timer_state_t::finished && rig.m_timer.ticks( ) == 300 && split_is( rig.m_timer, 1, "Vault Entrance", 250 ) &&
			                      split_is( rig.m_timer, 2, "Hub", 260 ) && split_is( rig.m_timer, 3, "Crazier Box", 300 );

			// the autosplitter row off: the start rule starts nothing.
			rig.m_timer.set_enabled( false );
			rig.m_timer.set_category( "sp", false );
			rig.load( "sp_a1_intro1", 0 );
			rig.input( "camera_intro", "TeleportToView", "", 0 );
			const bool disabled = rig.m_timer.state( ) != timer::timer_state_t::running;

			return same_chapter && chapter && sla_locked && sla && menu && coop && course_5 && course_6 && disabled;
		}

		// the category setting is a choice labelled with the categories'
		// names; SLA is offered only with experimental categories on, and a
		// stored SLA reads as the default while it isn't.
		bool test_fullgame_category_setting( ) {
			Config config;
			rig_t  rig;
			if( !rig.install( nullptr, &config ) )
				return false;

			const setting_id_t    category     = config.find( fullgame::category_setting );
			const setting_id_t    experimental = config.find( fullgame::experimental_setting );
			const setting_info_t* info         = config.info( category );
			if( !info || info->m_type != setting_type_t::choice || info->m_choice_count != fullgame::category_count )
				return false;

			// the four main categories, then the end of the list.
			const bool listed = std::strcmp( info->m_choices[ 0 ].m_label, "Single Player: No SLA" ) == 0 && std::strcmp( info->m_choices[ 3 ].m_id, "coop_all" ) == 0 &&
			                    info->m_choices[ 4 ].m_id == nullptr && std::strcmp( config.text( category ), "sp" ) == 0;
			const bool locked = !config.set_text( category, "sp_sla" ) && config.set_text( category, "coop_amc" ) && std::strcmp( rig.m_timer.category( ).m_id, "coop_amc" ) == 0;

			// experimental on: SLA is offered and picked.
			const bool offered = config.set_toggle( experimental, true ) && info->m_choices[ 4 ].m_id && config.set_text( category, "sp_sla" ) &&
			                     std::strcmp( rig.m_timer.category( ).m_id, "sp_sla" ) == 0;

			// off again: the stored SLA reads as the default until it's back.
			const bool hidden = config.set_toggle( experimental, false ) && info->m_choices[ 4 ].m_id == nullptr && std::strcmp( config.text( category ), "sp" ) == 0 &&
			                    std::strcmp( rig.m_timer.category( ).m_id, "sp" ) == 0;
			const bool restored = config.set_toggle( experimental, true ) && std::strcmp( rig.m_timer.category( ).m_id, "sp_sla" ) == 0;
			config.set_toggle( experimental, false );

			return listed && locked && offered && hidden && restored;
		}

		// a coop guest's run that follows the host's (#237): the host's
		// category, the host's time per level whatever the guest's own loads
		// and load removal, no splits or rules of its own, and the category
		// setting back once the run ends.
		bool test_fullgame_follow( ) {
			TempFolder folder{ "fullgame_follow" };
			Config     config;
			rig_t      rig;
			if( !rig.install( folder.path( ), &config ) )
				return false;
			rig.m_timer.set_load_removal( false );
			const setting_id_t category = config.find( fullgame::category_setting );

			const bool refused = !rig.m_timer.follow_start( "nope", 0 ) && !rig.m_timer.follow_level( 0, 0, "mp_coop_start" ) && !rig.m_timer.follow_split( "a", 1 ) &&
			                     rig.m_timer.state( ) == timer::timer_state_t::idle;

			rig.load( "mp_coop_start", 50 );
			const bool started = rig.m_timer.follow_start( "coop_amc", 100 ) && rig.m_timer.following( ) && std::strcmp( rig.m_timer.category( ).m_id, "coop_amc" ) == 0 &&
			                     rig.m_timer.problem( ) == nullptr;
			rig.frame( 160 );
			const bool counting = rig.m_timer.ticks( ) == 60;

			// its own rules and a setting change don't touch the host's run.
			rig.m_timer.start( 170 );
			rig.m_timer.end_rule( 0, 170 );
			config.set_text( category, "coop_all" );
			rig.frame( 170 );
			const bool kept = rig.m_timer.state( ) == timer::timer_state_t::running && rig.m_timer.ticks( ) == 70 && std::strcmp( rig.m_timer.category( ).m_id, "coop_amc" ) == 0;

			// a map change: no split of its own, and its long load (6 s of
			// frames that load removal off would count) adds nothing.
			rig.level_end( 400 );
			rig.load( "mp_coop_doors", 20 );
			const bool own  = rig.m_timer.ticks( ) == 300 && rig.m_timer.split_count( ) == 0;
			const bool host = rig.m_timer.follow_split( "Calibration", 300 ) && rig.m_timer.follow_level( 300, 5, "mp_coop_doors" );
			rig.frame( 80 );
			const bool synced = rig.m_timer.ticks( ) == 375 && split_is( rig.m_timer, 0, "Calibration", 300 );

			// the host's level line during the guest's load counts from its level start.
			rig.level_end( 200 );
			rig.m_timer.follow_split( "Doors", 495 );
			rig.m_timer.follow_level( 495, 3, "mp_coop_race_2" );
			rig.load( "mp_coop_race_2", 30 );
			const bool loaded = rig.m_timer.ticks( ) == 522;

			const bool stopped = rig.m_timer.follow_stop( 600, true ) && rig.m_timer.state( ) == timer::timer_state_t::finished && rig.m_timer.ticks( ) == 600 &&
			                     std::strcmp( rig.m_timer.category( ).m_id, "coop_all" ) == 0 && !rig.m_timer.follow_stop( 700, true );
			chamber_stats_t stats{ };
			const bool      stored = rig.flush( folder.path( ) ) && rig.m_store.chamber( "mp_coop_start", "fullgame:coop_amc", stats ) && stats.m_attempts == 1 && stats.m_finished == 1 &&
			                    stats.m_pb_ticks == 600;
			if( !( refused && started && counting && kept && own && host && synced && loaded && stopped && stored ) )
				std::printf( "  refused=%d started=%d counting=%d kept=%d own=%d host=%d synced=%d loaded=%d stopped=%d stored=%d ticks=%d\n", refused, started, counting, kept, own, host,
				             synced, loaded, stopped, stored, rig.m_timer.ticks( ) );

			return refused && started && counting && kept && own && host && synced && loaded && stopped && stored;
		}

		constexpr test_t tests[]{
		    { "fullgame names", test_fullgame_names },
		    { "fullgame run", test_fullgame_run },
		    { "fullgame options", test_fullgame_options },
		    { "fullgame category setting", test_fullgame_category_setting },
		    { "fullgame events", test_fullgame_events },
		    { "fullgame follow", test_fullgame_follow },
		};
	}

	test_table_t fullgame_tests( ) noexcept {
		return make_table( tests );
	}
}

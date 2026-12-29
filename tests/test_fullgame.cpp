#include "config.h"
#include "events.h"
#include "fullgame/fullgame.h"
#include "fullgame/fullgame_hud.h"
#include "fullgame_test_support.h"
#include "run/run_mode.h"
#include "store.h"
#include "test_support.h"
#include "tests.h"

#include <cstdio>
#include <cstring>
#include <string>
#include <utility>

namespace p2sr::tests {
	namespace {
		// the names splits and categories show.
		bool test_fullgame_names( ) {
			// the category's store key, and the names of maps and chapters.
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

			// a split name already used gets a number.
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

			// keys, category lookup, chapter numbers and all the names above.
			return std::strcmp( key, "fullgame:sp" ) == 0 &&
			       fullgame::find_category( "SP", false ) == &fullgame::categories[ 0 ] &&
			       !fullgame::find_category( "sp_sla", false ) && fullgame::find_category( "sp_sla", true ) &&
			       !fullgame::find_category( "speedy", true ) && !fullgame::find_category( nullptr, true ) &&
			       fullgame::map_chapter( "sp_a1_intro1" ) == 1 && fullgame::map_chapter( "sp_a3_00" ) == 6 &&
			       fullgame::map_chapter( "mp_coop_lobby_3" ) == 0 &&
			       fullgame::map_chapter( "mp_coop_paint_crazy_box" ) == 6 && chamber && transition && unknown &&
			       chapter && no_chapter && third && fresh && valid;
		}

		// a whole first run: waiting, running, the map change, a pause, a death and the moon shot.
		bool first_run_timed( fullgame_rig_t& rig ) {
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
			const bool split = rig.m_timer.ticks( ) == 100 && rig.m_timer.split_count( ) == 1 &&
			                   split_is( rig.m_timer, 0, "Container Ride", 100 );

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
			pass_maps_to( rig, "sp_a4_finale4" );
			rig.load( "sp_a4_finale4", 0 );
			rig.input( "@glados", "RunScriptCode", "SomethingElse()", 50 );
			const bool other_input = rig.m_timer.state( ) == timer::timer_state_t::running;
			rig.input( "@glados", "RunScriptCode", "BBPortalPlaced()", 90 );

			const std::size_t last     = rig.m_timer.split_count( ) - 1;
			const bool        finished = rig.m_timer.state( ) == timer::timer_state_t::finished &&
			                      rig.m_timer.ticks( ) == 300 &&
			                      split_is( rig.m_timer, 1, "Portal Carousel", 210 ) &&
			                      rig.m_timer.splits( )[ 1 ].m_segment == 110 &&
			                      split_is( rig.m_timer, last, "Finale 4", 300 ) && rig.m_timer.sum_of_best( ) == 300 &&
			                      rig.m_timer.splits( )[ 1 ].m_gold == no_time;

			return waiting && running && split && paused && death && other_input && finished;
		}

		// the second run is compared with the first's PB and golds, and a new game resets it.
		bool second_run_compares( fullgame_rig_t& rig ) {
			// the next run compares with that PB; a new game resets it.
			rig.load( "sp_a1_intro1", 0 );
			rig.input( "camera_intro", "TeleportToView", "", 10 );
			const bool compared = rig.m_timer.pb_ticks( ) == 300;
			rig.level_end( 60 );
			rig.load( "sp_a1_intro2", 0 );

			// the first run's segments are the golds: sum of best 3.00,
			// and this run's 0.50 Container Ride takes 0.50 off it.
			const bool ahead = split_is( rig.m_timer, 0, "Container Ride", 50 ) &&
			                   rig.m_timer.splits( )[ 0 ].m_pb_delta == -50 && rig.m_timer.splits( )[ 0 ].m_new_gold &&
			                   rig.m_timer.sum_of_best( ) == 250 && rig.m_timer.splits( )[ 0 ].m_segment == 50 &&
			                   rig.m_timer.splits( )[ 0 ].m_gold != no_time && rig.m_timer.splits( )[ 0 ].m_gold > 50;
			rig.level_end( 20 );
			rig.load( "sp_a1_intro1", 0 );
			rig.input( "camera_intro", "TeleportToView", "", 5 );

			const bool restarted = rig.m_timer.state( ) == timer::timer_state_t::running &&
			                       rig.m_timer.split_count( ) == 0 && rig.m_timer.ticks( ) == 0;

			return compared && ahead && restarted;
		}

		// a whole single player run in miniature: the start input, map
		// changes with loads between them, a pause, a death, the moon shot.
		bool test_fullgame_run( ) {
			TempFolder     folder{ "fullgame" };
			fullgame_rig_t rig;

			if( !rig.install( folder.path( ) ) )
				return false;

			if( !first_run_timed( rig ) )
				return false;

			const std::size_t split_count = rig.m_timer.split_count( );

			if( !rig.flush( folder.path( ) ) )
				return false;

			if( !second_run_compares( rig ) )
				return false;

			if( !rig.flush( folder.path( ) ) )
				return false;

			// the store holds both attempts, the PB and the golds.
			chamber_stats_t   stats{ };
			split_t           golds[ max_store_splits ]{ };
			const std::size_t gold_count = rig.m_store.gold_splits( "sp_a1_intro1", "fullgame:sp", golds,
			                                                        max_store_splits );

			return rig.m_store.chamber( "sp_a1_intro1", "fullgame:sp", stats ) && stats.m_attempts == 2 &&
			       stats.m_finished == 1 && stats.m_pb_ticks == 300 && gold_count == split_count &&
			       timer::find_split( golds, gold_count, "Container Ride" )->m_ticks == 50;
		}

		// a single player run whose Container Ride takes length ticks, then the moon shot.
		bool finish_ride_run( fullgame_rig_t& rig, const TempFolder& folder, std::int32_t length ) {
			rig.load( "sp_a1_intro1", 0 );
			rig.input( "camera_intro", "TeleportToView", "", 10 );
			rig.level_end( 10 + length );
			pass_maps_to( rig, "sp_a4_finale4" );
			rig.load( "sp_a4_finale4", 0 );
			rig.input( "@glados", "RunScriptCode", "BBPortalPlaced()", 90 );

			return rig.m_timer.state( ) == timer::timer_state_t::finished && rig.flush( folder.path( ) );
		}

		// the stored PB and Container Ride gold are these.
		bool stored_is( fullgame_rig_t& rig, std::int32_t pb, std::int32_t ride ) {
			chamber_stats_t   stats{ };
			split_t           golds[ max_store_splits ]{ };
			const std::size_t count = rig.m_store.gold_splits( "sp_a1_intro1", "fullgame:sp", golds, max_store_splits );
			const split_t*    gold  = timer::find_split( golds, count, "Container Ride" );

			return rig.m_store.chamber( "sp_a1_intro1", "fullgame:sp", stats ) && stats.m_pb_ticks == pb && gold &&
			       gold->m_ticks == ride;
		}

		// a practice run, however fast, leaves the category's golds and
		// PB as they were.
		bool test_fullgame_practice_golds( ) {
			// a timer with a store.
			TempFolder     folder{ "fullgame" };
			fullgame_rig_t rig;

			if( !rig.install( folder.path( ) ) )
				return false;

			const fullgame::Timer& timer = rig.m_timer;

			// a run that counts, a faster practice run, then another that counts.
			const bool first = finish_ride_run( rig, folder, 200 ) && !timer.practice( ) && stored_is( rig, 290, 200 );
			rig.m_events.dispatch( mode_changed_event_t{ run_mode_t::practice, run_mode_t::run } );
			const bool practiced = finish_ride_run( rig, folder, 50 ) && timer.practice( ) && stored_is( rig, 290, 200 );
			rig.m_events.dispatch( mode_changed_event_t{ run_mode_t::run, run_mode_t::practice } );

			const bool counted = finish_ride_run( rig, folder, 100 ) && !timer.practice( ) && stored_is( rig, 190, 100 );
			if( !( first && practiced && counted ) )
				std::printf( "  first=%d practiced=%d counted=%d\n", first, practiced, counted );

			return first && practiced && counted;
		}

		constexpr std::uint32_t cheats = run_mode::reason_bit( run_mode::reason_t::cheats );

		// a whole run, with cheats on for one frame when cheat; true once it finished and was written.
		bool finish_cheat_run( fullgame_rig_t& rig, const TempFolder& folder, bool cheat ) {
			rig.load( "sp_a1_intro1", 0 );
			rig.input( "camera_intro", "TeleportToView", "", 10 );
			rig.m_not_legal = cheat ? cheats : 0;
			rig.frame( 20 );
			rig.m_not_legal = 0;
			rig.level_end( 210 );
			pass_maps_to( rig, "sp_a4_finale4" );
			rig.load( "sp_a4_finale4", 0 );
			rig.input( "@glados", "RunScriptCode", "BBPortalPlaced()", 90 );

			return rig.m_timer.state( ) == timer::timer_state_t::finished && rig.flush( folder.path( ) );
		}

		// the single player run's stored stats.
		chamber_stats_t sp_stats( fullgame_rig_t& rig ) {
			chamber_stats_t stats{ };
			rig.m_store.chamber( "sp_a1_intro1", "fullgame:sp", stats );

			return stats;
		}

		// a run that stays legal though the badge says otherwise on a loading screen.
		bool loading_screen_ignored( fullgame_rig_t& rig ) {
			rig.load( "sp_a1_intro1", 0 );
			rig.input( "camera_intro", "TeleportToView", "", 10 );
			rig.m_not_legal       = cheats;
			rig.m_state.m_loading = true;
			rig.frame( 20 );
			rig.m_state.m_loading = false;
			rig.m_not_legal       = 0;
			rig.frame( 30 );

			return rig.m_timer.state( ) == timer::timer_state_t::running && rig.m_timer.counts( );
		}

		// a run the setup kept from counting, even for one frame in a map
		// (sv_cheats on and off again), is never stored: no PB, no gold, no
		// attempt. what the badge says on a loading screen isn't counted.
		bool test_fullgame_legality( ) {
			TempFolder     folder{ "fullgame" };
			fullgame_rig_t rig;

			if( !rig.install( folder.path( ) ) )
				return false;

			// a cheated run, a loading screen's badge, then a clean run.
			const bool cheated = finish_cheat_run( rig, folder, true ) && !rig.m_timer.counts( ) &&
			                     rig.m_timer.not_legal( ) == cheats && rig.m_timer.sum_of_best( ) == no_time &&
			                     sp_stats( rig ).m_attempts == 0;
			const bool loading = loading_screen_ignored( rig );

			const bool counted = finish_cheat_run( rig, folder, false ) && rig.m_timer.counts( ) &&
			                     sp_stats( rig ).m_pb_ticks == 290;
			if( !( cheated && loading && counted ) )
				std::printf( "  cheated=%d loading=%d counted=%d\n", cheated, loading, counted );

			return cheated && loading && counted;
		}

		// the fullgame element's place in the registry, or the registry's count.
		std::size_t fullgame_element( const hud::HudRegistry& registry ) {
			std::size_t index = 0;
			while( index < registry.count( ) && registry.element( index )->m_id != fullgame::FullgameHud::element_id )
				++index;

			return index;
		}

		// each part has its option, on by default.
		bool hud_has_options( hud::HudRegistry& registry ) {
			const std::size_t          index   = fullgame_element( registry );
			const hud::option_table_t  table   = registry.options( index );
			const hud::option_values_t values  = registry.values( index );
			bool                       options = index < registry.count( );

			for( const char* id : { "sum_of_best", "gold_flash" } )
				options = options && table.find( id ) < table.count( ) && values[ table.find( id ) ] == 1;

			// the time save went with its column: a layout saved with
			// it off still loads, its word skipped and the highlight's kept.
			const hud::option_values_t old = hud::parse_options( table, " time_save=0 gold_flash=0" );

			return options && table.find( "time_save" ) == table.count( ) && old[ table.find( "sum_of_best" ) ] == 1 &&
			       old[ table.find( "gold_flash" ) ] == 0;
		}

		// stores a finished run of the category, in one split.
		void record_run( fullgame_rig_t& rig, const char* id, std::int32_t ticks ) {
			const fullgame::category_t& category = *fullgame::find_category( id, false );
			attempt_t                   attempt{ };
			std::snprintf( attempt.m_map, sizeof( attempt.m_map ), "%s", category.m_first_map );
			fullgame::store_category( category, attempt.m_category, sizeof( attempt.m_category ) );
			attempt.m_result     = attempt_result_t::finished;
			attempt.m_ticks      = ticks;
			attempt.m_started_at = 1;
			const split_t split{ "End", ticks };
			rig.m_store.record_attempt( attempt, &split, 1 );
		}

		// the HUD through a first run with no history.
		bool hud_first_run( fullgame_rig_t& rig, const fullgame::FullgameHud& element ) {
			// no history: nothing to save, and no sum of best until the run
			// finishes, whose segments are it.
			const char* dash = "\xE2\x80\x94";
			rig.load( "sp_a1_intro1", 100 );
			rig.input( "camera_intro", "TeleportToView", "", 200 );
			const bool empty = std::strcmp( element.sum_of_best_text( ), dash ) == 0 &&
			                   element.split_text( )[ 0 ] == '\0' && element.pb_text( )[ 0 ] == '\0';
			rig.level_end( 300 );
			rig.load( "sp_a1_intro2", 1000 );
			const bool first = std::strcmp( element.split_text( ), "Container Ride" ) == 0 &&
			                   std::strcmp( element.split_time_text( ), "1.66" ) == 0 &&
			                   std::strcmp( element.sum_of_best_text( ), dash ) == 0 && element.gold( ) &&
			                   element.flash( );

			// the highlight goes after gold_flash_seconds of frames.
			for( std::int32_t tick = 1001; tick < 1100; ++tick )
				rig.frame( tick );

			const bool faded = !element.flash( ) && element.gold( );
			rig.level_end( 1110 );
			pass_maps_to( rig, "sp_a4_finale4" );
			rig.load( "sp_a4_finale4", 0 );
			rig.input( "@glados", "RunScriptCode", "BBPortalPlaced()", 90 );
			rig.frame( 91 );
			const bool finished = rig.m_timer.state( ) == timer::timer_state_t::finished &&
			                      std::strcmp( element.sum_of_best_text( ), "5.00" ) == 0;

			const bool passed = empty && first && faded && finished;
			if( !passed )
				std::printf( "  empty=%d first=%d faded=%d finished=%d\n", empty, first, faded, finished );

			return passed;
		}

		// the HUD through a second run that sets a gold, then a slower split.
		bool hud_second_run( fullgame_rig_t& rig, const fullgame::FullgameHud& element ) {
			// Container Ride in 0.83 against its 1.66: a gold, lit, and the sum of best 4.16.
			rig.load( "sp_a1_intro1", 0 );
			rig.input( "camera_intro", "TeleportToView", "", 10 );
			rig.level_end( 60 );
			rig.load( "sp_a1_intro2", 0 );
			const bool second = element.gold( ) && element.flash( ) && std::strcmp( element.pb_text( ), "5.00" ) == 0 &&
			                    std::strcmp( element.split_time_text( ), "0.83" ) == 0 &&
			                    std::strcmp( element.sum_of_best_text( ), "4.16" ) == 0;

			// Portal Carousel 0.50 slower than its gold: no light.
			rig.level_end( 140 );
			rig.load( "sp_a1_intro3", 0 );
			rig.frame( 80 );
			const bool slower = !element.gold( ) && !element.flash( ) &&
			                    std::strcmp( element.split_text( ), "Portal Carousel" ) == 0;

			const bool passed = second && slower;
			if( !passed )
				std::printf( "  second=%d slower=%d split=%s\n", second, slower, element.split_text( ) );

			return passed;
		}

		// the fullgame HUD element's sum of best, the last split's possible time save and its gold highlight, from a
		// first run with no history and a second that sets a gold; the editor has an option for each part.
		bool test_fullgame_hud_gold( ) {
			// the timer, its HUD element and the layout registry.
			TempFolder            folder{ "fullgame_hud" };
			fullgame_rig_t        rig;
			Ui                    ui;
			hud::HudRegistry      registry;
			fullgame::FullgameHud element;

			if( !rig.install( folder.path( ) ) )
				return false;

			registry.install( ui, nullptr );

			if( !element.install( ui, rig.m_events, registry, rig.m_timer ) )
				return false;

			const bool first_run = hud_first_run( rig, element );

			if( !rig.flush( folder.path( ) ) )
				return false;

			const bool second_run = hud_second_run( rig, element );

			const bool options = hud_has_options( registry );

			// take the element out, then report what failed.
			element.remove( );
			registry.remove( );

			if( !options )
				std::printf( "  options=0 sum=%s\n", element.sum_of_best_text( ) );

			return first_run && second_run && options;
		}

		// loads the map: does the fullgame element draw there?
		bool draws_on( fullgame_rig_t& rig, const hud::HudRegistry& registry, const char* map ) {
			rig.load( map, 0 );
			return registry.drawn( fullgame_element( registry ) );
		}

		// the element on each kind of map, for the category: only where its run could go on, or while one is going.
		bool test_fullgame_hud_maps( ) {
			fullgame_rig_t        rig;
			Ui                    ui;
			hud::HudRegistry      registry;
			fullgame::FullgameHud element;

			if( !rig.install( nullptr ) )
				return false;

			registry.install( ui, nullptr );
			registry.select( hud::layout_id_t::fullgame, 0.0, false );

			if( !element.install( ui, rig.m_events, registry, rig.m_timer ) )
				return false;

			// Single Player: not on a coop or workshop map.
			const bool single = draws_on( rig, registry, "sp_a1_intro1" ) && !draws_on( rig, registry, "mp_coop_doors" ) &&
			                    !draws_on( rig, registry, "workshop/1/a_map" );

			// a coop category there, and none of single player's maps then.
			rig.m_timer.set_category( "coop_amc", false );
			const bool coop = draws_on( rig, registry, "mp_coop_doors" ) && !draws_on( rig, registry, "sp_a1_intro1" );

			// a chamber in challenge mode is no part of a run.
			rig.m_timer.set_category( "sp", false );
			rig.m_state.m_challenge_mode = true;
			const bool chamber           = !draws_on( rig, registry, "sp_a1_intro1" );
			rig.m_state.m_challenge_mode = false;

			// a run that is going shows its time everywhere.
			rig.load( "sp_a1_intro1", 0 );
			rig.input( "camera_intro", "TeleportToView", "", 10 );
			const bool going = draws_on( rig, registry, "mp_coop_doors" );

			element.remove( );
			registry.remove( );

			if( !( single && coop && chamber && going ) )
				std::printf( "  single=%d coop=%d chamber=%d going=%d\n", single, coop, chamber, going );

			return single && coop && chamber && going;
		}

		// the HUD's sum of best is the selected category's: after
		// Cooperative: All Main Courses, Single Player shows its own, before
		// its run starts, and the coop one comes back with its category.
		bool test_fullgame_hud_category( ) {
			TempFolder            folder{ "fullgame_hud_category" };
			fullgame_rig_t        rig;
			Ui                    ui;
			hud::HudRegistry      registry;
			fullgame::FullgameHud element;

			if( !rig.install( folder.path( ) ) )
				return false;

			// a finished run of each: Single Player in 3.00, AMC in 9.00.
			for( const auto& [ id, ticks ] : { std::pair{ "sp", 180 }, std::pair{ "coop_amc", 540 } } )
				record_run( rig, id, ticks );

			if( !rig.flush( folder.path( ) ) )
				return false;

			// the element on screen.
			registry.install( ui, nullptr );

			if( !element.install( ui, rig.m_events, registry, rig.m_timer ) )
				return false;

			// switch categories and read the sum each time.
			rig.m_timer.set_category( "coop_amc", false );
			rig.frame( 1 );
			const bool coop = std::strcmp( element.sum_of_best_text( ), "9.00" ) == 0;
			rig.m_timer.set_category( "sp", false );
			rig.frame( 2 );
			const bool single = std::strcmp( element.sum_of_best_text( ), "3.00" ) == 0;
			rig.m_timer.set_category( "coop_amc", false );
			rig.frame( 3 );
			const bool back = std::strcmp( element.sum_of_best_text( ), "9.00" ) == 0;

			element.remove( );
			registry.remove( );

			if( !( coop && single && back ) )
				std::printf( "  coop=%d single=%d back=%d sum=%s\n", coop, single, back, element.sum_of_best_text( ) );

			return coop && single && back;
		}

		// each listener adds its event to the text it was given.
		void on_start( void* context, const timer_start_event_t& event ) {
			char line[ 128 ];
			std::snprintf( line, sizeof( line ), "start %d %s %s %d;", static_cast< int >( event.m_timer ), event.m_map,
			               event.m_category, event.m_tick );
			*static_cast< std::string* >( context ) += line;
		}

		// the timer's events, counted.
		void on_split( void* context, const timer_split_event_t& event ) {
			char line[ 128 ];
			std::snprintf( line, sizeof( line ), "split %d %s %d %d %d %d;", static_cast< int >( event.m_timer ),
			               event.m_name, event.m_index, event.m_ticks, event.m_segment, event.m_trigger ? 1 : 0 );
			*static_cast< std::string* >( context ) += line;
		}

		void on_reset( void* context, const timer_reset_event_t& event ) {
			char line[ 64 ];
			std::snprintf( line, sizeof( line ), "reset %d %d;", static_cast< int >( event.m_timer ), event.m_ticks );
			*static_cast< std::string* >( context ) += line;
		}

		void on_finish( void* context, const timer_finish_event_t& event ) {
			char line[ 64 ];
			std::snprintf( line, sizeof( line ), "finish %d %d %.2f;", static_cast< int >( event.m_timer ),
			               event.m_ticks, event.m_seconds );
			*static_cast< std::string* >( context ) += line;
		}

		// what a mod sees of the fullgame timer: its start, map splits
		// (never trigger splits), the finish and a reset, as text.
		bool test_fullgame_events( ) {
			fullgame_rig_t rig;
			std::string    seen;

			if( !rig.install( nullptr ) )
				return false;

			// listen to everything a mod can.
			rig.m_events.add_listener< timer_start_event_t >( &on_start, &seen );
			rig.m_events.add_listener< timer_split_event_t >( &on_split, &seen );
			rig.m_events.add_listener< timer_reset_event_t >( &on_reset, &seen );
			rig.m_events.add_listener< timer_finish_event_t >( &on_finish, &seen );

			// a whole run.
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

			// start, one split per map, finish, start and reset.
			const char* expected = "start 1 sp_a1_intro1 fullgame:sp 200;split 1 Container Ride 0 100 100 0;split 1 "
			                       "Portal Carousel 1 150 50 0;split 1 Finale 4 2 240 90 0;"
			                       "finish 1 240 4.00;start 1 sp_a1_intro1 fullgame:sp 10;reset 1 60;";
			if( seen != expected ) {
				std::printf( "  saw %s\n", seen.c_str( ) );
				return false;
			}

			return true;
		}

		// the demo playing and its tick, as the watched run is polled for them.
		struct demos_t {
			std::size_t  m_demo{ };
			std::int32_t m_carried{ };
			std::int32_t m_ticks{ };
			bool         m_playing{ true };
		};

		// the watched run the test's demos stand at; false once they stop.
		bool poll_demos( void* context, fullgame::watched_t& run ) {
			const auto& played = *static_cast< demos_t* >( context );
			run                = { played.m_demo, played.m_ticks - played.m_carried };

			return played.m_playing;
		}

		// counts the split events sent.
		void count_split( void* context, const timer_split_event_t& ) {
			++*static_cast< std::int32_t* >( context );
		}

		// a run that starts at Long Fall's time and ends on its second demo's tick 400, as its end rule fires there:
		// the final split and time hold until a seek back before it, and a later demo splits no more.
		bool watch_from_long_fall( fullgame_rig_t& rig ) {
			demos_t demos{ };
			rig.m_state.m_demo_playback = true;

			if( !rig.m_timer.watch(
			        &poll_demos, &demos,
			        { fullgame::long_fall_ticks, 1, 400, { { 0, 0, 500 }, { 500, 0, 700 }, { 1200, 0, 1000 } } } ) )
				return false;

			rig.load( "sp_a1_intro1", 0 );
			demos.m_ticks = 100;
			rig.frame( 100 );
			const bool from_fall = rig.m_timer.ticks( ) == fullgame::long_fall_ticks + 100;
			demos                = { 1, 500, 800, true };
			rig.load( "sp_a1_intro2", 300 );
			demos.m_ticks = 899;
			rig.frame( 399 );
			const std::int32_t final_ticks = fullgame::long_fall_ticks + 900;
			const bool         ended       = rig.m_timer.ticks( ) == final_ticks &&
			                   split_is( rig.m_timer, 1, "Portal Carousel", final_ticks ) &&
			                   rig.m_timer.split_count( ) == 2;
			demos.m_ticks = 950;
			rig.frame( 450 );
			const bool held = rig.m_timer.ticks( ) == final_ticks && rig.m_timer.split_count( ) == 2;
			demos.m_ticks   = 850;
			rig.frame( 350 );
			const bool back = rig.m_timer.ticks( ) == fullgame::long_fall_ticks + 850 &&
			                  rig.m_timer.split_count( ) == 1;
			demos = { 2, 1200, 1250, true };
			rig.load( "sp_a1_intro3", 50 );
			const bool after = rig.m_timer.ticks( ) == final_ticks && rig.m_timer.split_count( ) == 2;

			rig.m_timer.stop_watching( );
			const bool passed = from_fall && ended && held && back && after;
			if( !passed )
				std::printf( "  fall=%d ended=%d held=%d back=%d after=%d ticks=%d\n", from_fall, ended, held, back,
				             after, static_cast< int >( rig.m_timer.ticks( ) ) );

			return passed;
		}

		// a Vault save run timed by its timer's count (SP WR z0g5dney's first two demos): the first demo's 1404 ticks
		// count 20041, the save's 18980 from the start input on its tick 343; the run ends on the board's time, a tick
		// before the count's.
		bool watch_timer_count( fullgame_rig_t& rig ) {
			demos_t demos{ };
			rig.m_state.m_demo_playback = true;

			const fullgame::watch_bounds_t vault{ 0, 1, 2267, { { 0, 1404 - 20041, 20041 }, { 20041, 0, 2267 } } };
			if( !rig.m_timer.watch( &poll_demos, &demos, vault ) )
				return false;

			rig.load( "sp_a1_intro1", 0 );
			demos.m_ticks = 343;
			rig.frame( 343 );
			const bool at_start = rig.m_timer.ticks( ) == 18980;
			demos               = { 1, 1404, 1404 + 100, true };
			rig.load( "sp_a1_intro2", 100 );
			const bool second_demo = rig.m_timer.ticks( ) == 20141;
			demos.m_ticks          = 1404 + 2267;
			rig.frame( 2167 );
			const bool saved = second_demo && rig.m_timer.ticks( ) == 22308 &&
			                   split_is( rig.m_timer, 0, "Container Ride", 20041 ) &&
			                   split_is( rig.m_timer, 1, "Portal Carousel", 22308 );

			rig.m_timer.stop_watching( );
			const bool passed = at_start && saved;
			if( !passed )
				std::printf( "  vault=%d/%d ticks=%d\n", at_start, saved, static_cast< int >( rig.m_timer.ticks( ) ) );

			return passed;
		}

		// a jump to any demo: the run's time there is its count up
		// to that demo, and its splits those before it, as if the demos
		// before had played; each demo's split is known from the start.
		bool watch_with_jumps( fullgame_rig_t& rig ) {
			demos_t demos{ };
			rig.m_state.m_demo_playback = true;

			const fullgame::watch_bounds_t jumps{ 0,
			                                      3,
			                                      500,
			                                      { { 0, 0, 600, "sp_a1_intro1" },
			                                        { 600, 0, 300, "sp_a1_intro2" },
			                                        { 900, 0, 200, "sp_a1_intro2" },
			                                        { 1100, 0, 1000, "sp_a1_intro3" } } };
			if( !rig.m_timer.watch( &poll_demos, &demos, jumps ) )
				return false;

			const bool each = rig.m_timer.watched_split( 0 ) == 600 && rig.m_timer.watched_split( 1 ) == no_time &&
			                  rig.m_timer.watched_split( 2 ) == 1100 && rig.m_timer.watched_split( 3 ) == 1600 &&
			                  rig.m_timer.split_count( ) == 0;
			rig.load( "sp_a1_intro1", 0 );
			demos.m_ticks = 60;
			rig.frame( 60 );
			demos = { 3, 1100, 1130, true };
			rig.load( "sp_a1_intro3", 30 );
			const bool forward = rig.m_timer.ticks( ) == 1130 && rig.m_timer.split_count( ) == 2 &&
			                     split_is( rig.m_timer, 0, "Container Ride", 600 ) &&
			                     split_is( rig.m_timer, 1, "Portal Carousel", 1100 );
			demos.m_ticks = 1700;
			rig.frame( 600 );
			const bool finished = rig.m_timer.ticks( ) == 1600 && split_is( rig.m_timer, 2, "Portal Gun", 1600 );
			demos               = { 1, 600, 610, true };
			rig.load( "sp_a1_intro2", 10 );
			const bool jumped_back = rig.m_timer.ticks( ) == 610 && rig.m_timer.split_count( ) == 1 &&
			                         split_is( rig.m_timer, 0, "Container Ride", 600 );

			rig.m_timer.stop_watching( );
			const bool passed = each && forward && finished && jumped_back;
			if( !passed )
				std::printf( "  jumps=%d%d%d%d ticks=%d\n", each, forward, finished, jumped_back,
				             static_cast< int >( rig.m_timer.ticks( ) ) );

			return passed;
		}

		// three demos played in turn: the carried time, a split at the new map, and nothing kept once they stop.
		bool demos_split_then_stop( fullgame_rig_t& rig, const TempFolder& folder, const hud::HudRegistry& registry,
		                            const fullgame::FullgameHud& element, demos_t& demos, const std::int32_t& sent ) {
			const std::size_t index = fullgame_element( registry );

			// the first demo at 60 ticks; its start rule fires and starts nothing.
			rig.load( "sp_a1_intro1", 0 );
			demos.m_ticks = 60;
			rig.frame( 60 );
			const bool first = rig.m_timer.ticks( ) == 60 && rig.m_timer.split_count( ) == 0 &&
			                   registry.drawn( index ) && std::strcmp( element.time_text( ), "1.00" ) == 0;
			rig.input( "camera_intro", "TeleportToView", "", 70 );
			const bool no_live = rig.m_timer.state( ) == timer::timer_state_t::idle && rig.m_timer.watching( );

			// the next map's demo, the first's 600 ticks carried: a split there.
			demos.m_demo    = 1;
			demos.m_carried = 600;
			demos.m_ticks   = 630;
			rig.load( "sp_a1_intro2", 30 );
			const bool second = rig.m_timer.ticks( ) == 630 && split_is( rig.m_timer, 0, "Container Ride", 600 ) &&
			                    rig.m_timer.splits( )[ 0 ].m_pb_delta == 500 &&
			                    std::strcmp( element.split_text( ), "Container Ride" ) == 0 &&
			                    std::strcmp( element.time_text( ), "10.50" ) == 0;

			// the same map in the next demo (a save load, a hub visit): no split.
			demos.m_demo    = 2;
			demos.m_carried = 900;
			demos.m_ticks   = 950;
			rig.load( "sp_a1_intro2", 50 );
			const bool same = rig.m_timer.split_count( ) == 1 && rig.m_timer.ticks( ) == 950;

			// the demos stopped: the watch ends; nothing stored, no split sent.
			demos.m_playing             = false;
			rig.m_state.m_demo_playback = false;
			rig.m_state.m_map[ 0 ]      = '\0';
			rig.frame( 0 );
			const bool stopped = !rig.m_timer.watching( ) && rig.m_timer.ticks( ) == 0 &&
			                     rig.m_timer.split_count( ) == 0;
			chamber_stats_t stats{ };
			const bool      stored = rig.flush( folder.path( ) ) &&
			                    rig.m_store.chamber( "sp_a1_intro1", "fullgame:sp", stats ) && stats.m_attempts == 1 &&
			                    sent == 0;

			const bool passed = first && no_live && second && same && stopped && stored;
			if( !passed )
				std::printf( "  first=%d no_live=%d second=%d same=%d stopped=%d stored=%d ticks=%d time=%s\n", first,
				             no_live, second, same, stopped, stored, static_cast< int >( rig.m_timer.ticks( ) ),
				             element.time_text( ) );

			return passed;
		}

		// a fullgame run's demos playing back: the time carried from one demo to the next, a split where a new map's
		// demo begins against the PB, none for the same map again, nothing stored or sent and no live run meanwhile.
		// the HUD shows it, and nothing for a lone demo.
		bool test_fullgame_watch( ) {
			// the timer with its HUD element, on the fullgame layout.
			TempFolder            folder{ "fullgame_watch" };
			fullgame_rig_t        rig;
			Ui                    ui;
			hud::HudRegistry      registry;
			fullgame::FullgameHud element;

			if( !rig.install( folder.path( ) ) )
				return false;

			registry.install( ui, nullptr );

			if( !element.install( ui, rig.m_events, registry, rig.m_timer ) )
				return false;

			registry.select( hud::layout_id_t::fullgame, 0.0, false );
			const std::size_t index = fullgame_element( registry );

			// the PB: Container Ride at 100 ticks.
			rig.load( "sp_a1_intro1", 100 );
			rig.input( "camera_intro", "TeleportToView", "", 200 );
			rig.level_end( 300 );
			rig.load( "sp_a1_intro2", 1000 );
			rig.level_end( 1050 );
			pass_maps_to( rig, "sp_a4_finale4" );
			rig.load( "sp_a4_finale4", 0 );
			rig.input( "@glados", "RunScriptCode", "BBPortalPlaced()", 90 );

			if( !rig.flush( folder.path( ) ) )
				return false;

			std::int32_t sent = 0;
			rig.m_events.add_listener< timer_split_event_t >( &count_split, &sent );

			// a lone demo has no run to show.
			rig.m_state.m_demo_playback = true;
			rig.frame( 50 );
			const bool lone = index < registry.count( ) && !registry.drawn( index );

			demos_t demos{ };

			// each demo counts its length: 600, 300, 1000.
			if( !rig.m_timer.watch( &poll_demos, &demos,
			                        { 0, -1, 0, { { 0, 0, 600 }, { 600, 0, 300 }, { 900, 0, 1000 } } } ) )
				return false;

			const bool played = demos_split_then_stop( rig, folder, registry, element, demos, sent );

			// later watched runs, each with its own bounds.
			const bool long_fall = watch_from_long_fall( rig );
			const bool vault     = watch_timer_count( rig );
			const bool jumps     = watch_with_jumps( rig );

			element.remove( );
			registry.remove( );

			if( !lone )
				std::printf( "  lone=0\n" );

			return lone && played && long_fall && vault && jumps;
		}

		// per-chapter splits, with and without load removal.
		bool splits_by_chapter( fullgame_rig_t& rig ) {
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
			const bool chapter = split_is( rig.m_timer, 0, "The Courtesy Call", 200 + 240 ) &&
			                     rig.m_timer.ticks( ) == 200 + 361;
			rig.m_timer.set_load_removal( true );
			rig.m_timer.set_chapter_splits( false );

			return same_chapter && chapter;
		}

		// SLA needs the experimental switch, and times the menu.
		bool sla_times_the_menu( fullgame_rig_t& rig ) {
			// a category change ends the run as a reset; experimental ones need the switch.
			const bool sla_locked = !rig.m_timer.set_category( "sp_sla", false ) &&
			                        rig.m_timer.state( ) == timer::timer_state_t::running;
			const bool sla = rig.m_timer.set_category( "sp_sla", true ) &&
			                 rig.m_timer.state( ) == timer::timer_state_t::idle;

			// SLA: the menu counts, loads still don't.
			rig.load( "sp_a1_intro1", 0 );
			rig.input( "camera_intro", "TeleportToView", "", 0 );
			rig.level_end( 60 );
			rig.m_state.m_map[ 0 ] = '\0';
			rig.frame( 0, 1.0f );
			rig.frame( 0, 1.0f );
			rig.load( "sp_a1_intro1", 0 );
			const bool menu = rig.m_timer.ticks( ) == 60 + 120;

			return sla_locked && sla && menu;
		}

		// coop, all courses ends on course 6's outro, not course 5's.
		bool coop_all_needs_both_endings( fullgame_rig_t& rig ) {
			// coop, all courses: course 5's outro alone doesn't end the run.
			rig.m_state.m_coop_role = coop_role_t::host;
			const bool coop         = rig.m_timer.set_category( "coop_all", false );
			rig.load( "mp_coop_start", 0 );
			rig.input( "teleport_start", "Enable", "", 10 );
			rig.level_end( 110 );
			rig.load( "mp_coop_paint_longjump_intro", 0 );
			rig.input( "vault-movie_outro", "PlayMovieForAllPlayers", "", 100 );
			const bool course_5 = rig.m_timer.state( ) == timer::timer_state_t::running &&
			                      rig.m_timer.split_count( ) == 1 &&
			                      split_is( rig.m_timer, 0, "Calibration Course", 100 );
			rig.level_end( 150 );
			rig.load( "mp_coop_lobby_3", 0 );
			rig.level_end( 10 );
			rig.load( "mp_coop_paint_crazy_box", 0 );
			rig.input( "movie_outro", "PlayMovieForAllPlayers", "", 40 );
			const bool course_6 = rig.m_timer.state( ) == timer::timer_state_t::finished &&
			                      rig.m_timer.ticks( ) == 300 && split_is( rig.m_timer, 1, "Vault Entrance", 250 ) &&
			                      split_is( rig.m_timer, 2, "Hub", 260 ) &&
			                      split_is( rig.m_timer, 3, "Crazier Box", 300 );

			return coop && course_5 && course_6;
		}

		// per-chapter splits, loads counted without load removal, the timed
		// menu of the SLA category, coop's two endings, and the switches.
		bool test_fullgame_options( ) {
			// a timer with no store.
			fullgame_rig_t rig;

			if( !rig.install( nullptr ) )
				return false;

			const bool chapters = splits_by_chapter( rig );

			const bool sla_category = sla_times_the_menu( rig );

			const bool endings = coop_all_needs_both_endings( rig );

			// the autosplitter row off: the start rule starts nothing.
			rig.m_timer.set_enabled( false );
			rig.m_timer.set_category( "sp", false );
			rig.load( "sp_a1_intro1", 0 );
			rig.input( "camera_intro", "TeleportToView", "", 0 );
			const bool disabled = rig.m_timer.state( ) != timer::timer_state_t::running;

			return chapters && sla_category && endings && disabled;
		}

		// the category setting is a choice labelled with the categories'
		// names; SLA is offered only with experimental categories on, and a
		// stored SLA reads as the default while it isn't.
		bool test_fullgame_category_setting( ) {
			// the timer's settings in a config.
			Config         config;
			fullgame_rig_t rig;

			if( !rig.install( nullptr, &config ) )
				return false;

			const setting_id_t category     = config.find( fullgame::category_setting );
			const setting_id_t experimental = config.find( fullgame::experimental_setting );

			// the setting is a choice.
			const setting_info_t* info = config.info( category );
			if( !info || info->m_type != setting_type_t::choice || info->m_choice_count != fullgame::category_count )
				return false;

			// every category that isn't experimental, in the table's order,
			// then the end of the list: no SLA category among them.
			std::size_t offered_count = 0;
			std::size_t main_count    = 0;

			for( const fullgame::category_t& entry : fullgame::categories )
				main_count += entry.m_experimental ? 0 : 1;

			bool no_sla = true;
			while( offered_count < info->m_choice_count && info->m_choices[ offered_count ].m_id ) {
				no_sla = no_sla && !std::strstr( info->m_choices[ offered_count ].m_id, "sla" );
				++offered_count;
			}

			const bool listed = std::strcmp( info->m_choices[ 0 ].m_label, "Single Player: No SLA" ) == 0 &&
			                    std::strcmp( info->m_choices[ 3 ].m_id, "coop_all" ) == 0 &&
			                    std::strcmp( info->m_choices[ 4 ].m_id, "solo" ) == 0 && offered_count == main_count &&
			                    main_count + 10 == fullgame::category_count && no_sla &&
			                    std::strcmp( config.text( category ), "sp" ) == 0;
			const bool locked = !config.set_text( category, "sp_sla" ) && !config.set_text( category, "sp_sla_ch3" ) &&
			                    config.set_text( category, "coop_amc" ) &&
			                    std::strcmp( rig.m_timer.category( ).m_id, "coop_amc" ) == 0;

			// experimental on: SLA and its chapters are offered and picked.
			const bool offered = config.set_toggle( experimental, true ) && info->m_choices[ main_count ].m_id &&
			                     config.set_text( category, "sp_sla_ch3" ) && config.set_text( category, "sp_sla" ) &&
			                     std::strcmp( rig.m_timer.category( ).m_id, "sp_sla" ) == 0;

			// off again: the stored SLA reads as the default until it's back.
			const bool hidden = config.set_toggle( experimental, false ) &&
			                    info->m_choices[ main_count ].m_id == nullptr &&
			                    std::strcmp( config.text( category ), "sp" ) == 0 &&
			                    std::strcmp( rig.m_timer.category( ).m_id, "sp" ) == 0;
			const bool restored = config.set_toggle( experimental, true ) &&
			                      std::strcmp( rig.m_timer.category( ).m_id, "sp_sla" ) == 0;
			config.set_toggle( experimental, false );

			return listed && locked && offered && hidden && restored;
		}

		// the host's levels and splits set the time, whatever the guest's own loads take.
		bool followed_levels_keep_host_time( fullgame_rig_t& rig ) {
			// a map change: no split of its own, and its long load (6 s of
			// frames that load removal off would count) adds nothing.
			rig.level_end( 400 );
			rig.load( "mp_coop_doors", 20 );
			const bool own  = rig.m_timer.ticks( ) == 300 && rig.m_timer.split_count( ) == 0;
			const bool host = rig.m_timer.follow_split( "Calibration", 300 ) &&
			                  rig.m_timer.follow_level( 300, 5, "mp_coop_doors" );
			rig.frame( 80 );
			const bool synced = rig.m_timer.ticks( ) == 375 && split_is( rig.m_timer, 0, "Calibration", 300 );

			// the host's level line during the guest's load counts from its level start.
			rig.level_end( 200 );
			rig.m_timer.follow_split( "Doors", 495 );
			rig.m_timer.follow_level( 495, 3, "mp_coop_race_2" );
			rig.load( "mp_coop_race_2", 30 );
			const bool loaded = rig.m_timer.ticks( ) == 522;

			const bool passed = own && host && synced && loaded;
			if( !passed )
				std::printf( "  own=%d host=%d synced=%d loaded=%d\n", own, host, synced, loaded );

			return passed;
		}

		// a coop guest's run that follows the host's: the host's category, the host's time per level whatever the
		// guest's own loads and load removal, no splits or rules of its own, and the category setting back once the
		// run ends.
		bool test_fullgame_follow( ) {
			// a timer with a store and settings, load removal off.
			TempFolder     folder{ "fullgame_follow" };
			Config         config;
			fullgame_rig_t rig;

			if( !rig.install( folder.path( ), &config ) )
				return false;

			rig.m_timer.set_load_removal( false );
			const setting_id_t category = config.find( fullgame::category_setting );

			// nothing is followed without a known category and a start.
			const bool refused = !rig.m_timer.follow_start( "nope", 0 ) &&
			                     !rig.m_timer.follow_level( 0, 0, "mp_coop_start" ) &&
			                     !rig.m_timer.follow_split( "a", 1 ) &&
			                     rig.m_timer.state( ) == timer::timer_state_t::idle;

			// the host's run starts.
			rig.load( "mp_coop_start", 50 );
			const bool started = rig.m_timer.follow_start( "coop_any", 100 ) && rig.m_timer.following( ) &&
			                     std::strcmp( rig.m_timer.category( ).m_id, "coop_any" ) == 0 &&
			                     rig.m_timer.problem( ) == nullptr;
			rig.frame( 160 );
			const bool counting = rig.m_timer.ticks( ) == 60;

			// its own rules and a setting change don't touch the host's run.
			rig.m_timer.start( 170 );
			rig.m_timer.end_rule( 0, 170 );
			config.set_text( category, "coop_all" );
			rig.frame( 170 );
			const bool kept = rig.m_timer.state( ) == timer::timer_state_t::running && rig.m_timer.ticks( ) == 70 &&
			                  std::strcmp( rig.m_timer.category( ).m_id, "coop_any" ) == 0;

			const bool levels = followed_levels_keep_host_time( rig );

			// the host stops it, once.
			const bool stopped = rig.m_timer.follow_stop( 600, true ) &&
			                     rig.m_timer.state( ) == timer::timer_state_t::finished &&
			                     rig.m_timer.ticks( ) == 600 &&
			                     std::strcmp( rig.m_timer.category( ).m_id, "coop_all" ) == 0 &&
			                     !rig.m_timer.follow_stop( 700, true );

			// it is stored as the guest's own run.
			chamber_stats_t stats{ };

			const bool stored = rig.flush( folder.path( ) ) &&
			                    rig.m_store.chamber( "mp_coop_start", "fullgame:coop_any", stats ) &&
			                    stats.m_attempts == 1 && stats.m_finished == 1 && stats.m_pb_ticks == 600;
			if( !( refused && started && counting && kept && stopped && stored ) )
				std::printf( "  refused=%d started=%d counting=%d kept=%d stopped=%d stored=%d ticks=%d\n", refused,
				             started, counting, kept, stopped, stored, rig.m_timer.ticks( ) );

			return refused && started && counting && kept && levels && stopped && stored;
		}

		constexpr test_t tests[]{
		    { "fullgame names", test_fullgame_names },
		    { "fullgame hud gold", test_fullgame_hud_gold },
		    { "fullgame hud category", test_fullgame_hud_category },
		    { "fullgame hud maps", test_fullgame_hud_maps },
		    { "fullgame practice golds", test_fullgame_practice_golds },
		    { "fullgame legality", test_fullgame_legality },
		    { "fullgame run", test_fullgame_run },
		    { "fullgame options", test_fullgame_options },
		    { "fullgame category setting", test_fullgame_category_setting },
		    { "fullgame events", test_fullgame_events },
		    { "fullgame follow", test_fullgame_follow },
		    { "fullgame watch", test_fullgame_watch },
		};
	}

	test_table_t fullgame_tests( ) noexcept {
		return make_table( tests );
	}
}

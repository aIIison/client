#include "config.h"
#include "events.h"
#include "fullgame/fullgame.h"
#include "fullgame/fullgame_hud.h"
#include "store.h"
#include "test_support.h"
#include "tests.h"

#include <cstdio>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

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
			std::uint32_t   m_not_legal{ };  // run mode's reasons right now

			static std::int64_t fixed_clock( ) {
				return 1700000000;
			}

			bool install( const char* folder, Config* config = nullptr ) {
				m_state.m_interval_per_tick = default_interval_per_tick;
				fullgame::fullgame_sources_t sources{ &m_events, folder ? &m_store : nullptr, config, &fixed_clock };
				sources.m_not_legal = []( void* context ) { return static_cast< rig_t* >( context )->m_not_legal; };
				sources.m_not_legal_context = this;

				return ( !folder || m_store.open( folder ) ) && m_timer.install( sources );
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

		// the timer's split at index has that name and time.
		bool split_is( const fullgame::Timer& timer, std::size_t index, const char* name, std::int32_t ticks ) {
			return index < timer.split_count( ) && std::strcmp( timer.splits( )[ index ].m_split.m_name, name ) == 0 &&
			       timer.splits( )[ index ].m_split.m_ticks == ticks;
		}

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
		bool first_run_timed( rig_t& rig ) {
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
			rig.load( "sp_a4_finale4", 0 );
			rig.input( "@glados", "RunScriptCode", "SomethingElse()", 50 );
			const bool other_input = rig.m_timer.state( ) == timer::timer_state_t::running;
			rig.input( "@glados", "RunScriptCode", "BBPortalPlaced()", 90 );

			const bool finished = rig.m_timer.state( ) == timer::timer_state_t::finished &&
			                      rig.m_timer.ticks( ) == 300 && rig.m_timer.split_count( ) == 3 &&
			                      split_is( rig.m_timer, 1, "Portal Carousel", 210 ) &&
			                      rig.m_timer.splits( )[ 1 ].m_segment == 110 &&
			                      split_is( rig.m_timer, 2, "Finale 4", 300 ) && rig.m_timer.sum_of_best( ) == 300 &&
			                      rig.m_timer.splits( )[ 1 ].m_gold == no_time;

			return waiting && running && split && paused && death && other_input && finished;
		}

		// the second run is compared with the first's PB and golds, and a new game resets it.
		bool second_run_compares( rig_t& rig ) {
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
			TempFolder folder{ "fullgame" };
			rig_t      rig;

			if( !rig.install( folder.path( ) ) )
				return false;

			if( !first_run_timed( rig ) )
				return false;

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
			       stats.m_finished == 1 && stats.m_pb_ticks == 300 && gold_count == 3 &&
			       timer::find_split( golds, gold_count, "Container Ride" )->m_ticks == 50;
		}

		// a single player run whose Container Ride takes length ticks, then the moon shot.
		bool finish_ride_run( rig_t& rig, const TempFolder& folder, std::int32_t length ) {
			rig.load( "sp_a1_intro1", 0 );
			rig.input( "camera_intro", "TeleportToView", "", 10 );
			rig.level_end( 10 + length );
			rig.load( "sp_a4_finale4", 0 );
			rig.input( "@glados", "RunScriptCode", "BBPortalPlaced()", 90 );

			return rig.m_timer.state( ) == timer::timer_state_t::finished && rig.flush( folder.path( ) );
		}

		// the stored PB and Container Ride gold are these.
		bool stored_is( rig_t& rig, std::int32_t pb, std::int32_t ride ) {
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
			TempFolder folder{ "fullgame" };
			rig_t      rig;

			if( !rig.install( folder.path( ) ) )
				return false;

			// a run that counts, a faster practice run, then another that counts.
			const bool first = finish_ride_run( rig, folder, 200 ) && stored_is( rig, 290, 200 );
			rig.m_events.dispatch( mode_changed_event_t{ run_mode_t::practice, run_mode_t::run } );
			const bool practiced = finish_ride_run( rig, folder, 50 ) && stored_is( rig, 290, 200 );
			rig.m_events.dispatch( mode_changed_event_t{ run_mode_t::run, run_mode_t::practice } );

			const bool counted = finish_ride_run( rig, folder, 100 ) && stored_is( rig, 190, 100 );
			if( !( first && practiced && counted ) )
				std::printf( "  first=%d practiced=%d counted=%d\n", first, practiced, counted );

			return first && practiced && counted;
		}

		constexpr std::uint32_t cheats = 1u << 1;

		// a whole run, with cheats on for one frame when cheat; true once it finished and was written.
		bool finish_cheat_run( rig_t& rig, const TempFolder& folder, bool cheat ) {
			rig.load( "sp_a1_intro1", 0 );
			rig.input( "camera_intro", "TeleportToView", "", 10 );
			rig.m_not_legal = cheat ? cheats : 0;
			rig.frame( 20 );
			rig.m_not_legal = 0;
			rig.level_end( 210 );
			rig.load( "sp_a4_finale4", 0 );
			rig.input( "@glados", "RunScriptCode", "BBPortalPlaced()", 90 );

			return rig.m_timer.state( ) == timer::timer_state_t::finished && rig.flush( folder.path( ) );
		}

		// the single player run's stored stats.
		chamber_stats_t sp_stats( rig_t& rig ) {
			chamber_stats_t stats{ };
			rig.m_store.chamber( "sp_a1_intro1", "fullgame:sp", stats );

			return stats;
		}

		// a run that stays legal though the badge says otherwise on a loading screen.
		bool loading_screen_ignored( rig_t& rig ) {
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
			TempFolder folder{ "fullgame" };
			rig_t      rig;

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
		void record_run( rig_t& rig, const char* id, std::int32_t ticks ) {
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
		bool hud_first_run( rig_t& rig, const fullgame::FullgameHud& element ) {
			// no history: nothing to save, and no sum of best until the run
			// finishes, whose segments are it.
			const char* dash = "\xE2\x80\x94";
			rig.load( "sp_a1_intro1", 100 );
			rig.input( "camera_intro", "TeleportToView", "", 200 );
			const bool empty = std::strcmp( element.sum_of_best_text( ), dash ) == 0 &&
			                   element.split_text( )[ 0 ] == '\0';
			rig.level_end( 300 );
			rig.load( "sp_a1_intro2", 1000 );
			const bool first = std::strcmp( element.split_text( ), "Container Ride" ) == 0 &&
			                   std::strcmp( element.sum_of_best_text( ), dash ) == 0 && element.gold( ) &&
			                   element.flash( );

			// the highlight goes after gold_flash_seconds of frames.
			for( std::int32_t tick = 1001; tick < 1100; ++tick )
				rig.frame( tick );

			const bool faded = !element.flash( ) && element.gold( );
			rig.level_end( 1110 );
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
		bool hud_second_run( rig_t& rig, const fullgame::FullgameHud& element ) {
			// Container Ride in 0.83 against its 1.66: a gold, lit, and the sum of best 4.16.
			rig.load( "sp_a1_intro1", 0 );
			rig.input( "camera_intro", "TeleportToView", "", 10 );
			rig.level_end( 60 );
			rig.load( "sp_a1_intro2", 0 );
			const bool second = element.gold( ) && element.flash( ) &&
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

		// the fullgame HUD element's sum of best, the last split's possible
		// time save and its gold highlight, from a first run with no
		// history and a second that sets a gold; the editor has an option
		// for each part.
		bool test_fullgame_hud_gold( ) {
			// the timer, its HUD element and the layout registry.
			TempFolder            folder{ "fullgame_hud" };
			rig_t                 rig;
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

		// the HUD's sum of best is the selected category's: after
		// Cooperative: All Main Courses, Single Player shows its own, before
		// its run starts, and the coop one comes back with its category.
		bool test_fullgame_hud_category( ) {
			TempFolder            folder{ "fullgame_hud_category" };
			rig_t                 rig;
			Ui                    ui;
			hud::HudRegistry      registry;
			fullgame::FullgameHud element;

			if( !rig.install( folder.path( ) ) )
				return false;

			// a finished run of each: Single Player in 3.00, AMC in 9.00.
			for( const auto& [ id, ticks ] : { std::pair{ "sp", 180 }, std::pair{ "coop_amc", 540 } } ) {
				record_run( rig, id, ticks );
			}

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
			rig_t       rig;
			std::string seen;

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

		// a run that starts at Long Fall's time and ends on its second
		// demo's tick 400, as its end rule fires there: the final split
		// and time hold until a seek back before it, and a later demo
		// splits no more.
		bool watch_from_long_fall( rig_t& rig ) {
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

		// a Vault save run timed by its timer's count (SP WR z0g5dney's
		// first two demos): the first demo's 1404 ticks count 20041, the
		// save's 18980 from the start input on its tick 343; the run ends
		// on the board's time, a tick before the count's.
		bool watch_timer_count( rig_t& rig ) {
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
		bool watch_with_jumps( rig_t& rig ) {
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
		bool demos_split_then_stop( rig_t& rig, const TempFolder& folder, const hud::HudRegistry& registry,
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

		// a fullgame run's demos playing back: the time carried from
		// one demo to the next, a split where a new map's demo begins against
		// the PB, none for the same map again, nothing stored or sent and no
		// live run meanwhile. the HUD shows it, and nothing for a lone demo.
		bool test_fullgame_watch( ) {
			// the timer with its HUD element, on the fullgame layout.
			TempFolder            folder{ "fullgame_watch" };
			rig_t                 rig;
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
		bool splits_by_chapter( rig_t& rig ) {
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
		bool sla_times_the_menu( rig_t& rig ) {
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
		bool coop_all_needs_both_endings( rig_t& rig ) {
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
			rig_t rig;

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
			Config config;
			rig_t  rig;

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
		bool followed_levels_keep_host_time( rig_t& rig ) {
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

		// a coop guest's run that follows the host's: the host's
		// category, the host's time per level whatever the guest's own loads
		// and load removal, no splits or rules of its own, and the category
		// setting back once the run ends.
		bool test_fullgame_follow( ) {
			// a timer with a store and settings, load removal off.
			TempFolder folder{ "fullgame_follow" };
			Config     config;
			rig_t      rig;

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
			const bool started = rig.m_timer.follow_start( "coop_amc", 100 ) && rig.m_timer.following( ) &&
			                     std::strcmp( rig.m_timer.category( ).m_id, "coop_amc" ) == 0 &&
			                     rig.m_timer.problem( ) == nullptr;
			rig.frame( 160 );
			const bool counting = rig.m_timer.ticks( ) == 60;

			// its own rules and a setting change don't touch the host's run.
			rig.m_timer.start( 170 );
			rig.m_timer.end_rule( 0, 170 );
			config.set_text( category, "coop_all" );
			rig.frame( 170 );
			const bool kept = rig.m_timer.state( ) == timer::timer_state_t::running && rig.m_timer.ticks( ) == 70 &&
			                  std::strcmp( rig.m_timer.category( ).m_id, "coop_amc" ) == 0;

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
			                    rig.m_store.chamber( "mp_coop_start", "fullgame:coop_amc", stats ) &&
			                    stats.m_attempts == 1 && stats.m_finished == 1 && stats.m_pb_ticks == 600;
			if( !( refused && started && counting && kept && stopped && stored ) )
				std::printf( "  refused=%d started=%d counting=%d kept=%d stopped=%d stored=%d ticks=%d\n", refused,
				             started, counting, kept, stopped, stored, rig.m_timer.ticks( ) );

			return refused && started && counting && kept && levels && stopped && stored;
		}

		// fires a rule's input when it is an entity rule; load and map end
		// rules come from the loads and level ends themselves.
		void fire( rig_t& rig, const fullgame::rule_t& rule, std::int32_t tick ) {
			if( rule.m_kind == fullgame::rule_kind_t::entity )
				rig.input( rule.m_target_name, rule.m_input_name, rule.m_parameter ? rule.m_parameter : "", tick );
			else
				rig.frame( tick );
		}

		// one category, start to end: true when every step holds; says which didn't.
		bool plays_through( rig_t& rig, const fullgame::category_t& category ) {
			rig.m_state.m_coop_role = category.m_coop ? coop_role_t::host : coop_role_t::none;

			// the category's rules and where it starts from.
			const fullgame::rule_t& start = fullgame::start_rule( category, rig.m_timer.start_choice( ) );
			const fullgame::rule_t& end   = category.m_ends[ 0 ];
			const std::int32_t      at    = fullgame::start_ticks( category, rig.m_timer.start_choice( ) );
			const char*             away  = category.m_coop ? "mp_coop_lobby_3" : "sp_a3_00";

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
			if( end.m_kind == fullgame::rule_kind_t::entity ) {
				rig.input( end.m_target_name, end.m_input_name, end.m_parameter ? end.m_parameter : "", 20 );
			}
			else {
				rig.level_end( 20 );
				rig.load( away, 500 );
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

				rig_t rig;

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
		using kind    = fullgame::rule_kind_t;
		using session = fullgame::session_t;
		constexpr category_row_t category_rows[]{
		    { "sp", kind::entity, "sp_a1_intro1", 0, kind::entity, "sp_a4_finale4", "@glados", session::single_player },
		    { "sp_ch1", kind::entity, "sp_a1_intro1", 0, kind::end, "sp_a2_intro", nullptr, session::single_player },
		    { "sp_ch2", kind::load, "sp_a2_laser_intro", 0, kind::end, "sp_a2_fizzler_intro", nullptr,
		      session::single_player },
		    { "sp_ch3", kind::load, "sp_a2_sphere_peek", 0, kind::end, "sp_a2_pull_the_rug", nullptr,
		      session::single_player },
		    { "sp_ch4", kind::load, "sp_a2_column_blocker", 0, kind::end, "sp_a2_bts2", nullptr,
		      session::single_player },
		    { "sp_ch5", kind::load, "sp_a2_bts3", 0, kind::end, "sp_a2_core", nullptr, session::single_player },
		    { "sp_ch6", kind::load, "sp_a3_01", 4666, kind::end, "sp_a3_transition01", nullptr,
		      session::single_player },
		    { "sp_ch7", kind::load, "sp_a3_speed_ramp", 0, kind::end, "sp_a3_end", nullptr, session::single_player },
		    { "sp_ch8", kind::load, "sp_a4_intro", 0, kind::end, "sp_a4_jump_polarity", nullptr,
		      session::single_player },
		    { "sp_ch9", kind::load, "sp_a4_finale1", 0, kind::entity, "sp_a4_finale4", "@glados",
		      session::single_player },
		    { "coop_amc", kind::entity, "mp_coop_start", 0, kind::entity, "mp_coop_paint_longjump_intro",
		      "vault-movie_outro", session::coop },
		    { "coop_any", kind::entity, "mp_coop_start", 0, kind::entity, "mp_coop_paint_longjump_intro",
		      "vault-movie_outro", session::coop },
		    { "solo", kind::entity, "mp_coop_start", 0, kind::entity, "mp_coop_paint_longjump_intro",
		      "vault-movie_outro", session::splitscreen },
		    { "coop_c1", kind::load, "mp_coop_doors", 0, kind::end, "mp_coop_teambts", nullptr, session::coop },
		    { "coop_c2", kind::load, "mp_coop_fling_3", 0, kind::end, "mp_coop_fan", nullptr, session::coop },
		    { "coop_c3", kind::load, "mp_coop_wall_intro", 0, kind::end, "mp_coop_wall_5", nullptr, session::coop },
		    { "coop_c4", kind::load, "mp_coop_tbeam_redirect", 0, kind::end, "mp_coop_tbeam_end", nullptr,
		      session::coop },
		    { "coop_c5", kind::load, "mp_coop_paint_come_along", 0, kind::entity, "mp_coop_paint_longjump_intro",
		      "vault-movie_outro", session::coop },
		    { "coop_c6", kind::load, "mp_coop_separation_1", 0, kind::entity, "mp_coop_paint_crazy_box", "movie_outro",
		      session::coop },
		    { "solo_c3", kind::load, "mp_coop_wall_intro", 0, kind::end, "mp_coop_wall_5", nullptr,
		      session::splitscreen },
		    { "solo_c5", kind::load, "mp_coop_paint_come_along", 0, kind::entity, "mp_coop_paint_longjump_intro",
		      "vault-movie_outro", session::splitscreen },
		    { "solo_c6", kind::load, "mp_coop_separation_1", 0, kind::entity, "mp_coop_paint_crazy_box", "movie_outro",
		      session::splitscreen },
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
			                     category->m_coop == ( row.m_session != session::single_player );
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
			const bool  solo   = solo_timed_like_coop( );
			const bool  keys   = store_keys_kept( );
			const bool  sla_ok = sla_chapters_experimental( );
			std::string error;
			const bool  valid = rules_valid( error );

			if( !( solo && keys && sla_ok && valid ) )
				std::printf( "  solo=%d keys=%d sla=%d valid=%d %s\n", solo, keys, sla_ok, valid, error.c_str( ) );

			return solo && keys && sla_ok && valid;
		}

		// each start, in a full game and in a chapter: only its own input starts the run, at its time.
		bool each_start_fires_alone( rig_t& rig, Config& config, setting_id_t setting ) {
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
			const fullgame::start_plan_t saved = fullgame::start_plan( *fullgame::find_category( "sp", false ), vault );
			const fullgame::start_plan_t fresh = fullgame::start_plan( *fullgame::find_category( "sp_ch1", false ),
			                                                           new_game );
			const fullgame::start_plan_t chapter = fullgame::start_plan( *fullgame::find_category( "sp_ch3", false ),
			                                                             vault );
			const fullgame::start_plan_t course  = fullgame::start_plan( *fullgame::find_category( "coop_c3", false ),
			                                                             vault );
			const fullgame::start_plan_t solo    = fullgame::start_plan( *fullgame::find_category( "solo_c3", false ),
			                                                             new_game );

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
			Config config;
			rig_t  rig;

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
		bool save_restarts( rig_t& rig, Config& config, const char* id ) {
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
			Config config;
			rig_t  rig;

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
			rig_t rig;

			if( !rig.install( nullptr ) )
				return false;

			// as a guest, the course's first map starts nothing.
			rig.m_state.m_coop_role = coop_role_t::guest;
			rig.m_timer.set_category( "coop_c3", false );
			rig.load( "mp_coop_wall_intro", 100 );
			const bool own = rig.m_timer.state( ) == timer::timer_state_t::idle && rig.m_timer.problem( ) != nullptr;

			// the host's run is followed.
			const bool followed = rig.m_timer.follow_start( "coop_c3", 100 ) && rig.m_timer.following( ) &&
			                      std::strcmp( rig.m_timer.category( ).m_id, "coop_c3" ) == 0 &&
			                      rig.m_timer.problem( ) == nullptr;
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

		// a recording that begins with a level holds its ticks from its first
		// recorded tick, a few ticks after the level start, and the rules time
		// a run by its demos. the ticks are a hidden game run's: the
		// demos of sp_a1_intro1 and sp_a1_intro2 count from ticks 102 and 104,
		// their levels start at 98 and 94, and they hold 472 and 388 ticks.
		bool test_fullgame_demo_ticks( ) {
			rig_t rig;

			if( !rig.install( nullptr ) )
				return false;

			// the first map's demo begins before the start rule: the run
			// counts from the rule, as the demo's share of the run does.
			rig.load( "sp_a1_intro1", 98 );
			rig.frame( 121 );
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
			rig.m_events.dispatch( demo_start_event_t{ "intro2", 104 } );
			rig.frame( 129 );
			const bool held = before == 390 + 34 && rig.m_timer.ticks( ) == before;
			rig.frame( 140 );
			const bool counting = rig.m_timer.ticks( ) == 390 + 36;
			rig.level_end( 492 );
			const bool second = rig.m_timer.ticks( ) == 390 + 388;

			// the split at the map change and the finish in the last level
			// count from their demos too.
			rig.load( "sp_a4_finale4", 90 );
			const bool split = split_is( rig.m_timer, 1, "Portal Carousel", 778 );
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

		// the coop level timing events, as the engine bridge fires them.
		void coop_events( rig_t& rig, bool available ) {
			rig.m_events.set_available( event_t::coop_level_resume, available );
			rig.m_events.set_available( event_t::coop_level_transition, available );
		}

		// the game resumes at tick, as the coop level events say it.
		void resume( rig_t& rig, std::int32_t tick ) {
			rig.frame( tick );
			rig.m_events.dispatch( coop_level_resume_event_t{ rig.m_state.m_map, tick } );
		}

		// the level's end video starts at tick.
		void transition( rig_t& rig, std::int32_t tick ) {
			rig.frame( tick );
			rig.m_events.dispatch( coop_level_transition_event_t{ rig.m_state.m_map, tick } );
		}

		// adds one status line to the string.
		void collect_status( void* context, const char* line ) {
			*static_cast< std::string* >( context ) += line;
			*static_cast< std::string* >( context ) += '\n';
		}

		// paused time counts on sp_a1_wakeup in a single player run, and
		// nowhere else: the rules time the Betsrighter console pause.
		bool test_fullgame_wakeup_pause( ) {
			rig_t rig;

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
			const bool  after = rig.m_timer.ticks( ) == 535 + 30;
			std::string status;
			rig.m_timer.print_status( &collect_status, &status );
			const bool shown = status.find( "45 paused ticks on Wakeup" ) != std::string::npos;

			if( !( intro && live && wakeup && after && shown ) )
				std::printf( "  intro=%d live=%d wakeup=%d after=%d shown=%d (%d ticks)\n", intro, live, wakeup, after,
				             shown, static_cast< int >( rig.m_timer.ticks( ) ) );

			return intro && live && wakeup && after && shown;
		}

		// levels count from their resume, hold at their transition, and stop at a restart.
		bool coop_levels_resume_and_hold( rig_t& rig ) {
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
			rig_t rig;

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
			std::string status;
			rig.m_timer.print_status( &collect_status, &status );
			const bool exact = status.find( "aren't exact" ) == std::string::npos;

			if( !( loaded && finished && exact ) )
				std::printf( "  loaded=%d finished=%d exact=%d (%d ticks)\n", loaded, finished, exact,
				             static_cast< int >( rig.m_timer.ticks( ) ) );

			return levels && loaded && finished && exact;
		}

		// a course's load rule starts the run at its first map's resume, not
		// at its level start.
		bool test_fullgame_coop_course_start( ) {
			rig_t rig;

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

		// without the coop level timing events, a coop level counts from its
		// start to its end as before, and p2sr_status says the times aren't
		// the rules'. A followed run holds its time from the guest's
		// own transition until the host's split.
		bool test_fullgame_coop_fallback( ) {
			rig_t rig;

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
			std::string status;
			rig.m_timer.print_status( &collect_status, &status );
			const bool said = status.find( "coop times aren't exact to the rules" ) != std::string::npos;

			// a guest following the host: the host's count, held at the transition.
			rig_t guest;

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

		// the setup has that Betsrighter and Fly.
		bool setup_is( const fullgame::chapter_setup_t& setup, bool betsrighter, bool fly ) {
			return setup.m_betsrighter == betsrighter && setup.m_fly == fly;
		}

		// the category by its id, the experimental ones included.
		const fullgame::category_t* any_category( const char* id ) {
			return fullgame::find_category( id, true );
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

			rig_t rig;

			if( !config.load( folder.path( ) ) || !rig.m_store.open( folder.path( ) ) )
				return false;

			fullgame::fullgame_sources_t sources{ &rig.m_events, &rig.m_store, &config, &rig_t::fixed_clock };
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

		constexpr test_t tests[]{
		    { "fullgame chapter setups", test_chapter_setups },
		    { "fullgame chapter setup timer", test_chapter_setup_timer },
		    { "fullgame names", test_fullgame_names },
		    { "fullgame hud gold", test_fullgame_hud_gold },
		    { "fullgame hud category", test_fullgame_hud_category },
		    { "fullgame practice golds", test_fullgame_practice_golds },
		    { "fullgame legality", test_fullgame_legality },
		    { "fullgame coop rules", test_fullgame_coop_rules },
		    { "fullgame coop course start", test_fullgame_coop_course_start },
		    { "fullgame coop fallback", test_fullgame_coop_fallback },
		    { "fullgame demo ticks", test_fullgame_demo_ticks },
		    { "fullgame wakeup pause", test_fullgame_wakeup_pause },
		    { "fullgame categories", test_fullgame_categories },
		    { "fullgame table", test_fullgame_table },
		    { "fullgame starts", test_fullgame_starts },
		    { "fullgame save restarts", test_fullgame_save_restarts },
		    { "fullgame follow course", test_fullgame_follow_course },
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

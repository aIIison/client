#include "config.h"
#include "events.h"
#include "fullgame/fullgame.h"
#include "fullgame_screen/fullgame_screen.h"
#include "game_maps.h"
#include "practice_screen/practice_screen.h"
#include "store.h"
#include "test_support.h"
#include "tests.h"
#include "text.h"
#include "ui.h"

#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>

namespace p2sr::tests {
	namespace {
		constexpr const char* dash = "\xE2\x80\x94";

		std::size_t game_index( const char* file ) {
			for( std::size_t index = 0; index < game_map_count; ++index ) {
				if( std::strcmp( game_maps( )[ index ].m_file, file ) == 0 )
					return index;
			}

			return game_map_count;
		}

		// every official map once, single player then coop, in play order,
		// each with a name and a chapter; the transition maps sit where the
		// game plays them.
		bool test_game_maps( ) {
			const cm_map_t* maps = game_maps( );
			bool            once = game_map_count == cm_map_count + transition_map_count;
			for( std::size_t index = 0; index < game_map_count; ++index ) {
				once = once && maps[ index ].m_name && maps[ index ].m_name[ 0 ] && maps[ index ].m_chapter > 0 && game_index( maps[ index ].m_file ) == index;
				// single player first, chapters never going back.
				if( index > 0 ) {
					const cm_map_t& before = maps[ index - 1 ];
					once                   = once && ( before.m_mode == maps[ index ].m_mode ? before.m_chapter <= maps[ index ].m_chapter : before.m_mode == cm_mode_t::single_player );
				}
			}
			for( const cm_map_t& map : cm_maps )
				once = once && game_index( map.m_file ) < game_map_count;

			const bool order = game_index( "sp_a1_intro1" ) == 0 && game_index( "sp_a2_bts6" ) == game_index( "sp_a2_bts5" ) + 1 &&
			                   game_index( "sp_a3_00" ) == game_index( "sp_a2_core" ) + 1 && game_index( "sp_a3_00" ) + 1 == game_index( "sp_a3_01" ) &&
			                   game_index( "sp_a5_credits" ) == game_index( "sp_a4_finale4" ) + 1 && game_index( "mp_coop_start" ) == game_index( "sp_a5_credits" ) + 1 &&
			                   game_index( "mp_coop_lobby_3" ) == game_index( "mp_coop_start" ) + 2 && game_index( "mp_coop_credits" ) == game_index( "mp_coop_paint_longjump_intro" ) + 1;
			const bool chapters = maps[ game_index( "sp_a2_bts6" ) ].m_chapter == 5 && maps[ game_index( "sp_a3_00" ) ].m_chapter == 6 &&
			                      maps[ game_index( "mp_coop_start" ) ].m_chapter == 1 && text_is( maps[ game_index( "sp_a3_00" ) ].m_name, "Long Fall" );

			return once && order && chapters;
		}

		// rows per chapter, numbered; a map's chapter and index; the first map
		// of a chapter.
		bool test_practice_rows( ) {
			practice::map_row_t rows[ practice::max_rows ]{ };
			std::size_t         total{ };
			std::size_t         longest{ };
			for( std::size_t chapter = 0; chapter < cm::chapter_count; ++chapter ) {
				const std::size_t count = practice::build_rows( chapter, rows, practice::max_rows );
				total += count;
				longest = count > longest ? count : longest;
			}

			const std::size_t five = practice::build_rows( 4, rows, practice::max_rows );
			const bool        tube = five > 1 && text_is( rows[ five - 2 ].m_file, "sp_a2_bts6" ) && text_is( rows[ five - 2 ].m_name, "Tube Ride" ) &&
			                  text_is( rows[ five - 1 ].m_file, "sp_a2_core" );
			const std::size_t first    = practice::build_rows( 0, rows, practice::max_rows );
			const bool        numbered = first > 1 && text_is( rows[ 0 ].m_number, "01" ) && text_is( rows[ 1 ].m_number, "02" ) && text_is( rows[ 0 ].m_file, "sp_a1_intro1" );

			std::size_t  chapter{ };
			std::int32_t index{ };
			const bool   found = practice::find_map( "mp_coop_doors", chapter, index ) && chapter == 9 && game_maps( )[ index ].m_file == std::string{ "mp_coop_doors" } &&
			                   !practice::find_map( "nope", chapter, index ) && !practice::find_map( nullptr, chapter, index );

			const bool first_maps = text_is( fullgame::chapter_first_map( 0 ), "sp_a1_intro1" ) && text_is( fullgame::chapter_first_map( 5 ), "sp_a3_00" ) &&
			                        text_is( fullgame::chapter_first_map( 9 ), "mp_coop_start" ) && fullgame::chapter_first_map( cm::chapter_count ) == nullptr;

			return total == game_map_count && longest <= practice::max_rows && tube && numbered && found && first_maps;
		}

		// the newest .sav one folder down, by write time; none in an empty
		// or missing folder.
		bool test_newest_save( ) {
			TempFolder folder{ "saves" };
			const bool empty = !fullgame::newest_save( folder.path( ) ).m_found && !fullgame::newest_save( nullptr ).m_found &&
			                   !fullgame::newest_save( folder.file( "missing" ).c_str( ) ).m_found;

			std::error_code error;
			std::filesystem::create_directories( std::filesystem::u8path( folder.file( "1234" ) ), error );
			for( const char* name : { "1234/autosave.sav", "1234/quick.sav", "1234/quick.tga", "top.sav" } )
				std::ofstream{ std::filesystem::u8path( folder.file( name ) ) } << "save";
			const auto now = std::filesystem::file_time_type::clock::now( );
			std::filesystem::last_write_time( std::filesystem::u8path( folder.file( "1234/autosave.sav" ) ), now - std::chrono::minutes{ 10 }, error );
			std::filesystem::last_write_time( std::filesystem::u8path( folder.file( "top.sav" ) ), now - std::chrono::minutes{ 20 }, error );
			std::filesystem::last_write_time( std::filesystem::u8path( folder.file( "1234/quick.sav" ) ), now - std::chrono::minutes{ 5 }, error );
			std::filesystem::last_write_time( std::filesystem::u8path( folder.file( "1234/quick.tga" ) ), now, error );

			const fullgame::save_t save = fullgame::newest_save( folder.path( ) );
			return empty && save.m_found && text_is( save.m_name, "quick" ) && save.m_age_seconds >= 290 && save.m_age_seconds < 600;
		}

		// a fullgame store: Single Player has two finished runs, one with a
		// faster first split, and a reset.
		struct fullgame_store_t {
			TempFolder m_folder{ "fullgame_menu" };
			Store      m_store;
			char       m_key[ max_store_category ]{ };

			~fullgame_store_t( ) {
				m_store.close( );
			}

			void record( attempt_result_t result, std::int32_t first, std::int32_t second ) {
				attempt_t attempt{ };
				copy_text( attempt.m_map, fullgame::categories[ 0 ].m_first_map );
				copy_text( attempt.m_category, m_key );
				attempt.m_result = result;
				attempt.m_ticks  = second;
				split_t splits[ 2 ]{ { "Chapter 1", first }, { "Chapter 2", second } };
				m_store.record_attempt( attempt, splits, result == attempt_result_t::finished ? 2 : 0 );
			}

			bool fill( ) {
				fullgame::store_category( fullgame::categories[ 0 ], m_key, sizeof( m_key ) );
				if( !m_store.open( m_folder.path( ) ) )
					return false;
				record( attempt_result_t::finished, 6000, 10000 );
				record( attempt_result_t::finished, 5000, 10600 );
				record( attempt_result_t::reset, 0, 900 );
				m_store.close( );
				return m_store.open( m_folder.path( ) );
			}
		};

		const fullgame::category_t* category( const char* id ) {
			return fullgame::find_category( id, true );
		}

		// the categories offered, the current one's PB, sum of best and
		// attempts, and Continue.
		bool test_menu_view( ) {
			fullgame_store_t store;
			if( !store.fill( ) )
				return false;

			fullgame::menu_view_t view{ };
			fullgame::save_t      save{ };
			fullgame::build_menu_view( store.m_store, fullgame::categories[ 0 ], false, save, view );
			// Single Player: PB 10000 ticks (2:46.66), golds 5000 + 4000.
			char pb[ 16 ]{ };
			timer::format_time( 10000, pb, sizeof( pb ) );
			char sum[ 16 ]{ };
			timer::format_time( 9000, sum, sizeof( sum ) );
			char row_pb[ 24 ]{ };
			std::snprintf( row_pb, sizeof( row_pb ), "PB %s", pb );
			bool experimental_hidden = true;
			for( std::size_t row = 0; row < view.m_category_count; ++row )
				experimental_hidden = experimental_hidden && !fullgame::categories[ view.m_categories[ row ].m_index ].m_experimental;
			const bool sp = view.m_category == 0 && view.m_has_pb && text_is( view.m_pb, pb ) && view.m_has_sum_of_best && text_is( view.m_sum_of_best, sum ) &&
			                view.m_attempts == 3 && text_is( view.m_categories[ 0 ].m_pb, row_pb ) && text_is( view.m_categories[ 1 ].m_pb, "No PB yet" ) &&
			                experimental_hidden && view.m_category_count < fullgame::category_count && !view.m_has_continue && text_is( view.m_continue, "No save yet" );

			// a coop category has no runs; an experimental one shows with the setting.
			fullgame::build_menu_view( store.m_store, *category( "coop_all" ), true, save, view );
			const bool coop = view.m_category == 3 && !view.m_has_pb && text_is( view.m_pb, dash ) && !view.m_has_sum_of_best && text_is( view.m_sum_of_best, dash ) &&
			                  view.m_attempts == 0 && view.m_category_count == fullgame::category_count;

			save = { true, "quick", 300 };
			fullgame::build_menu_view( store.m_store, fullgame::categories[ 0 ], false, save, view );
			const bool resume = view.m_has_continue && std::strncmp( view.m_continue, "quick \xC2\xB7 ", 8 ) == 0;

			return sp && coop && resume;
		}

		// what the fullgame actions were asked.
		struct fullgame_log_t {
			std::string m_log;

			static bool start( void* context, const char* map, bool practice ) {
				auto& log = static_cast< fullgame_log_t* >( context )->m_log;
				log += practice ? "practice " : "start ";
				log += map;
				log += ';';
				return true;
			}

			static bool load( void* context, const char* save ) {
				auto& log = static_cast< fullgame_log_t* >( context )->m_log;
				log += "load ";
				log += save;
				log += ';';
				return true;
			}

			static bool lobby( void* context, const char* map, const char* category, bool practice ) {
				auto& log = static_cast< fullgame_log_t* >( context )->m_log;
				log += practice ? "lobby practice " : "lobby ";
				log += map;
				log += " (";
				log += category;
				log += ");";
				return true;
			}
		};

		// keys and actions: New game starts the category's first map as a
		// run, Chapter select in practice, Continue only with a save; the
		// category follows the timer's setting; no frame while closed.
		bool test_fullgame_screen( ) {
			fullgame_store_t store;
			TempFolder       saves{ "fullgame_saves" };
			if( !store.fill( ) )
				return false;

			Ui                 ui;
			Config             config;
			Events             events;
			fullgame_log_t     log;
			const setting_id_t setting = config.add( { fullgame::category_setting, "client", "Fullgame", "Category", "", setting_type_t::text, 0.0, 0.0, 0.0, fullgame::default_category } );

			fullgame::FullgameScreen            screen;
			fullgame::FullgameScreen::sources_t sources{ };
			sources.m_ui      = &ui;
			sources.m_store   = &store.m_store;
			sources.m_config  = &config;
			sources.m_events  = &events;
			sources.m_saves   = saves.path( );
			sources.m_actions = { &fullgame_log_t::start, &fullgame_log_t::load, &fullgame_log_t::lobby, &log };
			if( !screen.install( sources ) || events.listener_count( event_t::frame ) != 0 )
				return false;

			// no save: Continue is off and does nothing.
			const bool opened = screen.open( ) && ui.showing( fullgame::FullgameScreen::screen_id ) && events.listener_count( event_t::frame ) == 1;
			const bool greyed = !screen.view( ).m_has_continue && !screen.resume( );
			screen.key( 72 );  // Enter: New game
			screen.key( 92 );  // Right: chapter 2
			screen.key( 27 );  // P: that chapter in practice
			screen.close( );
			const bool closed = !ui.showing( fullgame::FullgameScreen::screen_id ) && events.listener_count( event_t::frame ) == 0;

			// a save shows up the next time it opens.
			std::ofstream{ std::filesystem::u8path( saves.file( "autosave.sav" ) ) } << "save";
			screen.open( );
			const bool resumable = screen.view( ).m_has_continue && screen.resume( );

			// Down picks the next category through the setting; Left stays in its mode.
			screen.key( 93 );
			const bool coop = text_is( config.text( setting ), "coop_amc" ) && screen.view( ).m_category == 1 && screen.chapter( ) == 9;
			screen.key( 90 );
			screen.key( 72 );
			screen.select_chapter( 0 );
			const bool kept = screen.chapter( ) == 9;

			// a running map closes it.
			game_state_t state{ };
			std::snprintf( state.m_map, sizeof( state.m_map ), "mp_coop_start" );
			events.dispatch( frame_event_t{ 1, 0.0f, &state } );
			const bool left = !screen.showing( ) && events.listener_count( event_t::frame ) == 0;

			// a coop category's New game asks the coop lobby for a campaign run
			// on the calibration course, never start_map (#390).
			const bool actions = text_is( log.m_log.c_str( ), "start sp_a1_intro1;practice sp_a2_laser_intro;load autosave;lobby mp_coop_start (Cooperative: All Main Courses);" );

			screen.remove( );
			return opened && greyed && closed && resumable && coop && kept && left && actions;
		}

		// every coop category's New game and Chapter select go to the coop
		// lobby on the run's map, a single player one still starts the map,
		// and without the lobby a coop one says so instead of starting (#390).
		bool test_fullgame_coop_lobby( ) {
			fullgame_store_t   store;
			Ui                 ui;
			Config             config;
			fullgame_log_t     log;
			const setting_id_t setting = config.add( { fullgame::category_setting, "client", "Fullgame", "Category", "", setting_type_t::text, 0.0, 0.0, 0.0, fullgame::default_category } );

			fullgame::FullgameScreen            screen;
			fullgame::FullgameScreen::sources_t sources{ };
			sources.m_ui      = &ui;
			sources.m_store   = &store.m_store;
			sources.m_config  = &config;
			sources.m_actions = { &fullgame_log_t::start, &fullgame_log_t::load, &fullgame_log_t::lobby, &log };
			if( !store.m_store.open( store.m_folder.path( ) ) || !screen.install( sources ) || !screen.open( ) )
				return false;

			bool every = true;
			// the experimental categories aren't offered with fullgame_experimental off.
			for( const fullgame::category_t& category : fullgame::categories ) {
				if( category.m_experimental )
					continue;
				if( !config.set_text( setting, category.m_id ) )
					return false;
				log.m_log.clear( );
				const bool        started  = screen.new_game( );
				const std::string expected = category.m_coop ? std::string( "lobby " ) + category.m_first_map + " (" + category.m_name + ");" : std::string( "start " ) + category.m_first_map + ";";
				every                      = every && started && text_is( log.m_log.c_str( ), expected.c_str( ) );
			}

			// Chapter select on a coop category: course 2's first map, in practice, through the lobby.
			config.set_text( setting, "coop_amc" );
			screen.open( );
			log.m_log.clear( );
			const bool chapter = screen.play_chapter( 10 ) && text_is( log.m_log.c_str( ), "lobby practice mp_coop_fling_3 (Cooperative: All Main Courses);" );

			// no lobby: New game on a coop category fails, and nothing starts.
			sources.m_actions.m_coop_lobby = nullptr;
			screen.install( sources );
			log.m_log.clear( );
			const bool refused = !screen.new_game( ) && log.m_log.empty( );

			screen.remove( );
			return every && chapter && refused;
		}

		// what the practice action was asked.
		bool practice_start( void* context, const char* map ) {
			auto& log = *static_cast< std::string* >( context );
			log += map;
			log += ';';
			return true;
		}

		// it opens at the last map, keys move through it, Enter starts it in
		// practice and remembers it; no frame while closed.
		bool test_practice_screen( ) {
			Ui          ui;
			Config      config;
			Events      events;
			std::string log;

			practice::PracticeScreen            screen;
			practice::PracticeScreen::sources_t sources{ };
			sources.m_ui      = &ui;
			sources.m_config  = &config;
			sources.m_events  = &events;
			sources.m_actions = { &practice_start, &log };
			if( !screen.install( sources ) || events.listener_count( event_t::frame ) != 0 )
				return false;

			const setting_id_t last = config.find( practice::PracticeScreen::last_map_setting );
			config.set_text( last, "sp_a2_bts6" );
			const bool opened = screen.open( ) && ui.showing( practice::PracticeScreen::screen_id ) && screen.chapter( ) == 4 &&
			                    screen.selected( ) == static_cast< std::int32_t >( game_index( "sp_a2_bts6" ) ) && events.listener_count( event_t::frame ) == 1;
			screen.close( );
			const bool closed = !ui.showing( practice::PracticeScreen::screen_id ) && events.listener_count( event_t::frame ) == 0;

			// Right: the next chapter's first map; Down and Up; Enter starts it.
			screen.open( );
			screen.key( 92 );
			const bool next = screen.chapter( ) == 5 && screen.selected( ) == static_cast< std::int32_t >( game_index( "sp_a3_00" ) );
			screen.key( 93 );
			screen.key( 93 );
			screen.key( 91 );
			screen.key( 72 );
			const bool started = log == "sp_a3_01;" && text_is( config.text( last ), "sp_a3_01" );

			// coop courses are there too; Escape closes it.
			screen.select_chapter( 9 );
			const bool coop = screen.row_count( ) > 0 && text_is( screen.rows( )[ 0 ].m_file, "mp_coop_start" );
			screen.key( 81 );
			const bool escaped = !screen.showing( ) && events.listener_count( event_t::frame ) == 0;

			// the console's start selects the map, open or not.
			const bool console = screen.start_map( "mp_coop_doors" ) && screen.chapter( ) == 9 && !screen.start_map( "nope" ) && log == "sp_a3_01;mp_coop_doors;";

			screen.remove( );
			return opened && closed && next && started && coop && escaped && console;
		}

		constexpr test_t tests[]{
		    { "game maps", test_game_maps },
		    { "practice rows", test_practice_rows },
		    { "newest save", test_newest_save },
		    { "fullgame menu view", test_menu_view },
		    { "fullgame screen", test_fullgame_screen },
		    { "fullgame screen starts coop through the lobby", test_fullgame_coop_lobby },
		    { "practice screen", test_practice_screen },
		};
	}

	test_table_t menus_tests( ) noexcept {
		return make_table( tests );
	}
}

#include "config.h"
#include "display_format.h"
#include "events.h"
#include "files.h"
#include "fullgame/fullgame.h"
#include "fullgame/fullgame_screen.h"
#include "game_maps.h"
#include "practice/practice_screen.h"
#include "elements/row_window.h"
#include "fullgame_test_support.h"
#include "screen_input.h"
#include "store.h"
#include "takeover/takeover.h"
#include "test_support.h"
#include "tests.h"
#include "text.h"
#include "ui.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <string>
#include <system_error>
#include <thread>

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
			// the count, and each map once with a name, in mode and chapter order.
			const cm_map_t* maps = game_maps( );
			bool            once = game_map_count == cm_map_count + transition_map_count;

			for( std::size_t index = 0; index < game_map_count; ++index ) {
				once = once && maps[ index ].m_name && maps[ index ].m_name[ 0 ] && maps[ index ].m_chapter > 0 &&
				       game_index( maps[ index ].m_file ) == index;

				// single player first, chapters never going back.
				if( index > 0 ) {
					const cm_map_t& before = maps[ index - 1 ];
					once                   = once &&
					       ( before.m_mode == maps[ index ].m_mode ? before.m_chapter <= maps[ index ].m_chapter
					                                               : before.m_mode == cm_mode_t::single_player );
				}
			}

			// every challenge mode map is in the list.
			for( const cm_map_t& map : cm_maps )
				once = once && game_index( map.m_file ) < game_map_count;

			// where the transition maps and coop sit.
			const bool order = game_index( "sp_a1_intro1" ) == 0 &&
			                   game_index( "sp_a2_bts6" ) == game_index( "sp_a2_bts5" ) + 1 &&
			                   game_index( "sp_a3_00" ) == game_index( "sp_a2_core" ) + 1 &&
			                   game_index( "sp_a3_00" ) + 1 == game_index( "sp_a3_01" ) &&
			                   game_index( "sp_a5_credits" ) == game_index( "sp_a4_finale4" ) + 1 &&
			                   game_index( "mp_coop_start" ) == game_index( "sp_a5_credits" ) + 1 &&
			                   game_index( "mp_coop_lobby_3" ) == game_index( "mp_coop_start" ) + 2 &&
			                   game_index( "mp_coop_credits" ) == game_index( "mp_coop_paint_longjump_intro" ) + 1;
			const bool chapters = maps[ game_index( "sp_a2_bts6" ) ].m_chapter == 5 &&
			                      maps[ game_index( "sp_a3_00" ) ].m_chapter == 6 &&
			                      maps[ game_index( "mp_coop_start" ) ].m_chapter == 1 &&
			                      text_is( maps[ game_index( "sp_a3_00" ) ].m_name, "Long Fall" );

			return once && order && chapters;
		}

		// rows per chapter, numbered; a map's chapter and index.
		bool test_practice_rows( ) {
			practice::map_row_t rows[ practice::max_rows ]{ };
			std::size_t         total{ };
			std::size_t         longest{ };

			// every chapter's rows add up to all maps.
			for( std::size_t chapter = 0; chapter < cm::chapter_count; ++chapter ) {
				const std::size_t count = practice::build_rows( chapter, rows, practice::max_rows );
				total += count;
				longest = count > longest ? count : longest;
			}

			// chapter 5 ends with Tube Ride and the core; chapter 1 is numbered.
			const std::size_t five = practice::build_rows( 4, rows, practice::max_rows );
			const bool        tube = five > 1 && text_is( rows[ five - 2 ].m_file, "sp_a2_bts6" ) &&
			                  text_is( rows[ five - 2 ].m_name, "Tube Ride" ) &&
			                  text_is( rows[ five - 1 ].m_file, "sp_a2_core" );
			const std::size_t first    = practice::build_rows( 0, rows, practice::max_rows );
			const bool        numbered = first > 1 && text_is( rows[ 0 ].m_number, "01" ) &&
			                      text_is( rows[ 1 ].m_number, "02" ) && text_is( rows[ 0 ].m_file, "sp_a1_intro1" );

			// a map is found by name.
			std::size_t  chapter{ };
			std::int32_t index{ };
			const bool   found = practice::find_map( "mp_coop_doors", chapter, index ) && chapter == 9 &&
			                   game_maps( )[ index ].m_file == std::string{ "mp_coop_doors" } &&
			                   !practice::find_map( "nope", chapter, index ) &&
			                   !practice::find_map( nullptr, chapter, index );

			return total == game_map_count && longest <= practice::max_rows && tube && numbered && found;
		}

		// the newest .sav one folder down, by write time; none in an empty
		// or missing folder.
		bool test_newest_save( ) {
			// an empty, a null and a missing folder have none.
			TempFolder folder{ "saves" };
			const bool empty = !fullgame::newest_save( folder.path( ) ).m_found &&
			                   !fullgame::newest_save( nullptr ).m_found &&
			                   !fullgame::newest_save( folder.file( "missing" ).c_str( ) ).m_found;

			// saves of different ages; the .tga is newer but no save.
			std::error_code error;
			std::filesystem::create_directories( std::filesystem::u8path( folder.file( "1234" ) ), error );

			for( const char* name : { "1234/autosave.sav", "1234/quick.sav", "1234/quick.tga", "top.sav" } )
				write_file( folder.file( name ), "save" );

			const auto now = std::filesystem::file_time_type::clock::now( );
			std::filesystem::last_write_time( std::filesystem::u8path( folder.file( "1234/autosave.sav" ) ),
			                                  now - std::chrono::minutes{ 10 }, error );
			std::filesystem::last_write_time( std::filesystem::u8path( folder.file( "top.sav" ) ),
			                                  now - std::chrono::minutes{ 20 }, error );
			std::filesystem::last_write_time( std::filesystem::u8path( folder.file( "1234/quick.sav" ) ),
			                                  now - std::chrono::minutes{ 5 }, error );
			std::filesystem::last_write_time( std::filesystem::u8path( folder.file( "1234/quick.tga" ) ), now, error );

			const fullgame::save_t save = fullgame::newest_save( folder.path( ) );
			return empty && save.m_found && text_is( save.m_name, "quick" ) && save.m_age_seconds >= 290 &&
			       save.m_age_seconds < 600;
		}

		// a fullgame store: Single Player has two finished runs, one with a
		// faster first split, and a reset; Chapter 3 has one finished run.
		struct fullgame_store_t {
			TempFolder m_folder{ "fullgame_menu" };
			Store      m_store;

			~fullgame_store_t( ) {
				m_store.close( );
			}

			void record( const char* id, attempt_result_t result, std::int32_t first, std::int32_t second ) {
				const fullgame::category_t& category = *fullgame::find_category( id, true );
				attempt_t                   attempt{ };
				copy_text( attempt.m_map, category.m_first_map );
				fullgame::store_category( category, attempt.m_category, sizeof( attempt.m_category ) );
				attempt.m_result = result;
				attempt.m_ticks  = second;
				split_t splits[ 2 ]{ { "Chapter 1", first }, { "Chapter 2", second } };
				m_store.record_attempt( attempt, splits, result == attempt_result_t::finished ? 2 : 0 );
			}

			bool fill( ) {
				if( !m_store.open( m_folder.path( ) ) )
					return false;

				record( "sp", attempt_result_t::finished, 6000, 10000 );
				record( "sp", attempt_result_t::finished, 5000, 10600 );
				record( "sp", attempt_result_t::reset, 0, 900 );
				record( "sp_ch3", attempt_result_t::finished, 2000, 3000 );
				m_store.close( );

				return m_store.open( m_folder.path( ) );
			}
		};

		// the ids of a view's category rows, joined by spaces.
		std::string row_ids( const fullgame::menu_view_t& view ) {
			std::string ids;

			for( std::size_t row = 0; row < view.m_category_count; ++row ) {
				ids += row ? " " : "";
				ids += fullgame::categories[ view.m_categories[ row ].m_index ].m_id;
			}

			return ids;
		}

		// the category rows' ids once the view shows this category.
		std::string ids_of( fullgame_store_t& store, fullgame::menu_view_t& view, const char* id, bool experimental ) {
			const fullgame::save_t        save{ };
			const fullgame::saves_found_t found{ true, true, true };
			fullgame::build_menu_view(
			    store.m_store, { any_category( id ), experimental, &fullgame::start_choices[ 0 ], found, save }, view );

			return row_ids( view );
		}

		// speedrun.com's groups: Full game (Single Player SLA last, only
		// with the experimental switch), Chapters (the SLA ones after them,
		// the same way), Courses (coop, then Solo Co-op).
		bool test_menu_groups( ) {
			// a store with some runs.
			fullgame_store_t store;

			if( !store.fill( ) )
				return false;

			fullgame::menu_view_t view{ };

			// full game, chapters and courses, with and without SLA.
			const bool full = ids_of( store, view, "sp", false ) == "sp coop_amc coop_any coop_all solo" &&
			                  view.m_group == 0 &&
			                  ids_of( store, view, "coop_any", true ) == "sp coop_amc coop_any coop_all solo sp_sla" &&
			                  view.m_group == 0 &&
			                  ids_of( store, view, "sp_sla", true ) == "sp coop_amc coop_any coop_all solo sp_sla";
			const bool chapters =
			    ids_of( store, view, "sp_ch1", false ) ==
			        "sp_ch1 sp_ch2 sp_ch3 sp_ch4 sp_ch5 sp_ch6 sp_ch7 sp_ch8 sp_ch9" &&
			    view.m_group == 1 &&
			    ids_of( store, view, "sp_ch9", true ) ==
			        "sp_ch1 sp_ch2 sp_ch3 sp_ch4 sp_ch5 sp_ch6 sp_ch7 sp_ch8 sp_ch9 sp_sla_ch1 sp_sla_ch2 sp_sla_ch3 "
			        "sp_sla_ch4 sp_sla_ch5 sp_sla_ch6 sp_sla_ch7 sp_sla_ch8 sp_sla_ch9";
			const bool courses =
			    ids_of( store, view, "solo_c4", false ) ==
			        "coop_c1 coop_c2 coop_c3 coop_c4 coop_c5 coop_c6 solo_c1 solo_c2 solo_c3 solo_c4 solo_c5 solo_c6" &&
			    view.m_group == 2;

			// every category is in exactly one group.
			std::size_t grouped = 0;

			for( const char* id : { "sp", "sp_ch1", "coop_c1" } ) {
				ids_of( store, view, id, true );
				grouped += view.m_category_count;
			}

			return full && chapters && courses && grouped == fullgame::category_count;
		}

		// Chapter 3 counts its own runs only, apart from the betsrighter variant's.
		bool chapter_three_view( fullgame_store_t& store ) {
			fullgame::menu_view_t         view{ };
			const fullgame::save_t        save{ };
			const fullgame::saves_found_t found{ true, true, true };

			// Chapter 3 with betsrighter: no run under fullgame:sp_ch3_bets.
			fullgame::build_menu_view(
			    store.m_store, { any_category( "sp_ch3" ), false, &fullgame::start_choices[ 0 ], found, save }, view );
			const bool variant = !view.m_has_pb && text_is( view.m_categories[ 2 ].m_pb, dash );

			// without it: its own run only, under fullgame:sp_ch3.
			fullgame::build_menu_view(
			    store.m_store,
			    { any_category( "sp_ch3" ), false, &fullgame::start_choices[ 0 ], found, save, false, false }, view );
			char chapter_pb[ 16 ]{ };
			timer::format_time( 3000, chapter_pb, sizeof( chapter_pb ) );
			const bool chapter = text_is( view.m_name, "Chapter 3: The Return" ) && view.m_has_pb &&
			                     text_is( view.m_pb, chapter_pb ) && view.m_has_sum_of_best &&
			                     text_is( view.m_sum_of_best, chapter_pb ) &&
			                     text_is( view.m_categories[ 2 ].m_pb, chapter_pb ) &&
			                     text_is( view.m_categories[ 1 ].m_pb, dash ) && variant;

			return chapter;
		}

		bool continue_names_save( fullgame_store_t& store ) {
			// with a save, Continue names it.
			const fullgame::save_t        save{ true, "quick", 300 };
			const fullgame::saves_found_t found{ true, true, true };
			fullgame::menu_view_t         view{ };
			fullgame::build_menu_view(
			    store.m_store, { &fullgame::categories[ 0 ], false, &fullgame::start_choices[ 0 ], found, save },
			    view );
			const bool resume = view.m_has_continue && std::strncmp( view.m_continue, "Quicksave, ", 11 ) == 0;
			const bool labels = text_is( fullgame::save_label( "autosave" ), "Autosave" ) &&
			                    text_is( fullgame::save_label( "autosavedangerous" ), "Autosave" ) &&
			                    text_is( fullgame::save_label( "p2sr_containerride" ), "p2sr_containerride" );

			return resume && labels;
		}

		// each entry's PB, sum of best and attempts come from its own store
		// key; Continue shows the newest save.
		bool test_menu_view( ) {
			fullgame_store_t store;

			if( !store.fill( ) )
				return false;

			// the view of Single Player.
			fullgame::menu_view_t         view{ };
			fullgame::save_t              save{ };
			const fullgame::saves_found_t found{ true, true, true };
			fullgame::build_menu_view(
			    store.m_store, { &fullgame::categories[ 0 ], false, &fullgame::start_choices[ 0 ], found, save },
			    view );

			// Single Player: PB 10000 ticks (2:46.66), golds 5000 + 4000.
			char pb[ 16 ]{ };
			timer::format_time( 10000, pb, sizeof( pb ) );
			char sum[ 16 ]{ };
			timer::format_time( 9000, sum, sizeof( sum ) );
			const bool sp = view.m_category == 0 && view.m_has_pb && text_is( view.m_pb, pb ) &&
			                view.m_has_sum_of_best && text_is( view.m_sum_of_best, sum ) &&
			                text_is( view.m_categories[ 0 ].m_pb, pb ) &&
			                text_is( view.m_categories[ 1 ].m_pb, dash ) && !view.m_has_continue &&
			                text_is( view.m_continue, "No save yet" );

			// a coop category has no runs.
			fullgame::build_menu_view(
			    store.m_store, { any_category( "coop_all" ), true, &fullgame::start_choices[ 0 ], found, save }, view );
			const bool coop = view.m_category == 3 && !view.m_has_pb && text_is( view.m_pb, dash ) &&
			                  !view.m_has_sum_of_best && text_is( view.m_sum_of_best, dash );

			return sp && coop && chapter_three_view( store ) && continue_names_save( store );
		}

		// the start choice shows for single player's full game and chapter
		// 1 only; a save the client doesn't have is off, with where to put
		// it; Solo Co-op can't start yet.
		bool test_menu_starts( ) {
			fullgame_store_t store;

			if( !store.fill( ) )
				return false;

			fullgame::menu_view_t           view{ };
			const fullgame::save_t          save{ };
			const fullgame::saves_found_t   found{ true, false, true };
			const fullgame::start_choice_t& vault = *fullgame::find_start_choice( "vault" );
			fullgame::build_menu_view( store.m_store, { &fullgame::categories[ 0 ], false, &vault, found, save },
			                           view );

			// a missing save is off, with a note.
			const char* note  = "The Container Ride save is missing from this client: reinstall it to add it.";
			const bool  shown = view.m_start_choice && view.m_start_count == fullgame::start_choice_count &&
			                   view.m_start == 2 && view.m_starts[ 0 ].m_available && !view.m_starts[ 1 ].m_available &&
			                   view.m_starts[ 2 ].m_available &&
			                   text_is( view.m_starts[ 1 ].m_name, "Container Ride save" ) && view.m_has_start_note &&
			                   text_is( view.m_start_note, note );

			fullgame::build_menu_view( store.m_store, { any_category( "sp_ch1" ), false, &vault, found, save }, view );
			const bool chapter_one = view.m_start_choice && view.m_has_start_note;
			fullgame::build_menu_view( store.m_store, { any_category( "sp_ch2" ), false, &vault, found, save }, view );
			const bool chapter_two = !view.m_start_choice && !view.m_has_start_note;

			return shown && chapter_one && chapter_two;
		}

		// the run saves are found by name in the client's folder; nothing else counts.
		bool test_run_saves( ) {
			// only the two save names count.
			TempFolder                    folder{ "run_saves" };
			const fullgame::saves_found_t none = fullgame::find_run_saves( folder.path( ) );
			const fullgame::saves_found_t null = fullgame::find_run_saves( nullptr );

			for( const char* name : { "p2sr_vault.sav", "vault.sav", "p2sr_containerride.txt" } )
				write_file( folder.file( name ), "save" );

			const fullgame::saves_found_t some = fullgame::find_run_saves( folder.path( ) );

			return none[ 0 ] && !none[ 1 ] && !none[ 2 ] && null[ 0 ] && !null[ 1 ] && !null[ 2 ] && some[ 0 ] &&
			       !some[ 1 ] && some[ 2 ];
		}

		// what the fullgame actions were asked.
		struct fullgame_log_t {
			std::string m_log;
			std::size_t m_run_modes{ };  // Play's switches to Run mode

			static void run_mode( void* context ) {
				++static_cast< fullgame_log_t* >( context )->m_run_modes;
			}

			static bool start( void* context, const char* map, bool practice ) {
				auto& log = static_cast< fullgame_log_t* >( context )->m_log;
				log += practice ? "practice " : "start ";
				log += map;
				log += ';';

				return true;
			}

			static bool load( void* context, const char* save, bool practice ) {
				auto& log = static_cast< fullgame_log_t* >( context )->m_log;
				log += practice ? "practice load " : "load ";
				log += save;
				log += ';';

				return true;
			}

			static bool resume( void* context, const char* save ) {
				static_cast< fullgame_log_t* >( context )->m_log += std::string( "continue " ) + save + ";";

				return true;
			}

			static bool splitscreen( void* context, const char* map, bool practice ) {
				auto& log = static_cast< fullgame_log_t* >( context )->m_log;
				log += practice ? "splitscreen practice " : "splitscreen ";
				log += map;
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

		// a screen over a store, a config with the timer's settings, the
		// game's and the client's save folders, and a log of its actions.
		struct fullgame_screen_t {
			fullgame_store_t         m_store;
			TempFolder               m_saves{ "fullgame_saves" };
			TempFolder               m_run_saves{ "fullgame_run_saves" };
			Ui                       m_ui;
			Config                   m_config;
			Events                   m_events;
			fullgame_log_t           m_log;
			setting_id_t             m_category{ invalid_setting };
			setting_id_t             m_start{ invalid_setting };
			fullgame::Timer*         m_screen_timer{ };  // the run that is going; null: none
			fullgame::FullgameScreen m_screen;

			~fullgame_screen_t( ) {
				m_screen.remove( );
			}

			// user_data: the Board tab's cache folder; null: no Board tab.
			bool install( bool lobby = true, const char* user_data = nullptr ) {
				m_category = m_config.add( { fullgame::category_setting, "client", "Fullgame", "Category", "",
				                             setting_type_t::text, 0.0, 0.0, 0.0, fullgame::default_category } );
				m_start    = m_config.add( { fullgame::start_setting, "client", "Fullgame", "Single player start", "",
				                             setting_type_t::text, 0.0, 0.0, 0.0, fullgame::default_start } );
				fullgame::FullgameScreen::sources_t sources{ };
				sources.m_ui                 = &m_ui;
				sources.m_store              = &m_store.m_store;
				sources.m_config             = &m_config;
				sources.m_events             = &m_events;
				sources.m_saves              = m_saves.path( );
				sources.m_run_saves          = m_run_saves.path( );
				sources.m_actions            = { &fullgame_log_t::start, &fullgame_log_t::load,
                                      lobby ? &fullgame_log_t::lobby : nullptr, &m_log, &fullgame_log_t::splitscreen };
				sources.m_actions.m_run_mode = &fullgame_log_t::run_mode;
				sources.m_actions.m_continue = &fullgame_log_t::resume;
				sources.m_timer              = m_screen_timer;
				sources.m_user_data          = user_data;

				return m_store.fill( ) && m_screen.install( sources );
			}

			// the log since the last call.
			std::string take( ) {
				std::string log;
				log.swap( m_log.m_log );

				return log;
			}
		};

		// keys and groups: the screen opens on the timer's category, Left and
		// Right change the group, Up and Down the category (through the
		// timer's setting); Continue only with a save; no frame while closed.
		bool test_fullgame_screen( ) {
			// a closed screen listens to no frames.
			fullgame_screen_t fixture;

			if( !fixture.install( ) || fixture.m_events.listener_count( event_t::frame ) != 0 )
				return false;

			// opens on the timer's category.
			fullgame::FullgameScreen& screen = fixture.m_screen;
			Config&                   config = fixture.m_config;

			const bool opened = screen.open( ) && fixture.m_ui.showing( fullgame::FullgameScreen::screen_id ) &&
			                    fixture.m_events.listener_count( event_t::frame ) == 1 && screen.view( ).m_group == 0 &&
			                    screen.view( ).m_category == 0;
			const bool greyed = !screen.view( ).m_has_continue && !screen.resume( );

			// the arrow keys move through groups and categories.
			screen.key( 92 );  // Right: Chapters, its first category
			const bool chapters = text_is( config.text( fixture.m_category ), "sp_ch1" ) && screen.view( ).m_group == 1;
			screen.key( 93 );  // Down: Chapter 2
			screen.key( 93 );  // Down: Chapter 3
			const bool chapter = text_is( config.text( fixture.m_category ), "sp_ch3" ) &&
			                     screen.view( ).m_category_count == 9;
			screen.key( 92 );  // Right: Courses
			const bool courses = text_is( config.text( fixture.m_category ), "coop_c1" ) && screen.view( ).m_group == 2;
			screen.key( 92 );  // Right: nothing past Courses
			screen.key( 91 );  // Up: nothing above the first
			const bool edges = text_is( config.text( fixture.m_category ), "coop_c1" );
			screen.select_group( 0 );
			screen.key( 81 );  // Escape
			const bool closed = !fixture.m_ui.showing( fullgame::FullgameScreen::screen_id ) &&
			                    fixture.m_events.listener_count( event_t::frame ) == 0;

			// a save shows up the next time it opens.
			write_file( fixture.m_saves.file( "autosave.sav" ), "save" );
			screen.open( );
			const bool resumable = screen.view( ).m_has_continue && screen.resume( ) &&
			                       fixture.take( ) == "continue autosave;";

			// a running map closes it.
			game_state_t state{ };
			std::snprintf( state.m_map, sizeof( state.m_map ), "sp_a1_intro1" );
			fixture.m_events.dispatch( frame_event_t{ 1, 0.0f, &state } );
			const bool left = !screen.showing( ) && fixture.m_events.listener_count( event_t::frame ) == 0;

			return opened && greyed && chapters && chapter && courses && edges && closed && resumable && left;
		}

		// is that chapter's page offering these setups?
		bool offers( const fullgame::FullgameScreen& screen, bool betsrighter, bool fly ) {
			return screen.view( ).m_offers_betsrighter == betsrighter && screen.view( ).m_offers_fly == fly;
		}

		// a chapter's setups are chosen on its page: which chapters offer which, the keys and the clicks, and the PB of
		// the chosen variant.
		bool test_fullgame_chapter_setups( ) {
			fullgame_screen_t fixture;
			if( !fixture.install( ) )
				return false;

			Config&            config      = fixture.m_config;
			const setting_id_t betsrighter = config.add( { fullgame::betsrighter_setting, "client", "Fullgame", "", "",
			                                               setting_type_t::toggle, 1.0, 0.0, 0.0, nullptr } );
			const setting_id_t fly         = config.add( { fullgame::fly_setting, "client", "Fullgame", "", "",
			                                               setting_type_t::toggle, 1.0, 0.0, 0.0, nullptr } );

			// chapter 1, the full game and coop have none: their keys change nothing.
			fullgame::FullgameScreen& screen = fixture.m_screen;
			bool                      none   = screen.open( );

			for( const char* id : { "sp", "sp_ch1", "coop_c1" } ) {
				config.set_text( fixture.m_category, id );
				screen.open( );  // open already: shown again
				screen.key( ui_key::f );
				none = none && offers( screen, false, false ) && !screen.select_betsrighter( 0 ) &&
				       !screen.select_fly( 0 );
			}

			// chapter 3 chooses betsrighter, with Tab or a click, and shows that variant's PB.
			config.set_text( fixture.m_category, "sp_ch3" );
			screen.open( );
			const bool with = offers( screen, true, false ) && screen.view( ).m_betsrighter && !screen.view( ).m_has_pb;

			screen.key( ui_key::tab );
			const bool without = !config.toggle( betsrighter ) && !screen.view( ).m_betsrighter &&
			                     screen.view( ).m_has_pb;
			const bool clicked = screen.select_betsrighter( 1 ) && config.toggle( betsrighter );

			// chapter 9 chooses both.
			config.set_text( fixture.m_category, "sp_ch9" );
			screen.open( );
			const bool nine = offers( screen, true, true ) && config.toggle( fly );
			screen.key( ui_key::f );
			const bool grounded = !config.toggle( fly ) && !screen.view( ).m_fly && config.toggle( betsrighter );

			return none && with && without && clicked && nine && grounded;
		}

		// speedrun.com for the Board tab: a board of 150 runs, and the requests it saw.
		struct board_network_t {
			std::atomic_int m_requests{ };

			static os::http_response_t answer( void* context, const os::http_request_t& request ) {
				auto* network = static_cast< board_network_t* >( context );
				++network->m_requests;
				os::http_response_t response;
				std::string         body{ "{\"data\":{\"runs\":[" };

				for( int place = 1; place <= 150; ++place ) {
					body += ( place > 1 ? ",{\"place\":" : "{\"place\":" ) + std::to_string( place ) +
					        ",\"run\":{\"id\":\"r" + std::to_string( place ) +
					        "\",\"times\":{\"primary_t\":" + std::to_string( 3000 + place ) +
					        "},\"players\":[{\"rel\":\"guest\",\"name\":\"g\"}]}}";
				}

				body += "]}}";
				request.m_sink( request.m_sink_context, body.data( ), body.size( ) );
				response.m_status   = os::http_status_t::ok;
				response.m_code     = 200;
				response.m_received = body.size( );

				return response;
			}
		};

		// frames until the board is in.
		bool board_in( fullgame_screen_t& fixture ) {
			const game_state_t state{ };

			for( std::uint64_t frame = 1; frame < 1000; ++frame ) {
				fixture.m_events.dispatch( frame_event_t{ frame, 0.01f, &state } );

				if( !fixture.m_screen.board( ).m_loading )
					return true;

				std::this_thread::sleep_for( std::chrono::milliseconds{ 5 } );
			}

			return false;
		}

		// the Board tab asks for the whole board once, says how many runs it has, and scrolls to its last one.
		bool test_fullgame_whole_board( ) {
			TempFolder        data{ "fullgame_whole_board" };
			board_network_t   network;
			fullgame_screen_t fixture;
			fixture.m_screen.set_board_transport( &board_network_t::answer, &network );

			if( !fixture.install( true, data.path( ) ) || !fixture.m_screen.open( ) )
				return false;

			fullgame::FullgameScreen&     screen = fixture.m_screen;
			const fullgame::board_view_t& board  = screen.board( );
			screen.show_board( true );

			if( !board_in( fixture ) || screen.board_runs( ) != 150 ||
			    !text_is( board.m_head, "150 runs from speedrun.com" ) )
				return false;

			screen.scroll_board( 140 );
			bool placed = board.m_count == fullgame::board_window_rows;

			for( std::size_t slot = 0; slot < board.m_count; ++slot ) {
				const fullgame::board_row_t& row = board.m_rows[ slot ];

				placed = placed && row.m_run >= 126 && row.m_run < 150 && row_window_slot( row.m_run, 24 ) == slot &&
				         text_is( row.m_rank, ( "#" + std::to_string( row.m_run + 1 ) ).c_str( ) );
			}

			return placed && network.m_requests == 1;
		}

		// the stats, on the card's runs page: the selected
		// category's stats from the store as the screen opens, following the
		// selection; Escape closes the screen.
		bool test_fullgame_stats( ) {
			fullgame_screen_t fixture;

			if( !fixture.install( ) || !fixture.m_screen.open( ) )
				return false;

			fullgame::FullgameScreen& screen = fixture.m_screen;
			char                      median[ 16 ]{ };
			display::format_time( 10300, median, sizeof( median ) );
			const attempts::stats_view_t& stats = screen.stats( );

			const bool single = text_is( stats.m_attempts, "3" ) && text_is( stats.m_finished, "2 / 3" ) &&
			                    text_is( stats.m_median, median ) && !stats.m_has_best;

			// they follow the selection: this chapter has none.
			screen.select_category( static_cast< std::int32_t >( any_category( "sp_ch3" ) - fullgame::categories ) );
			const bool chapter = text_is( stats.m_attempts, "0" );

			screen.key( 81 );  // Escape: the screen

			return single && chapter && !screen.showing( );
		}

		// New game and each run save, from Play, Practice and Enter; a missing save starts nothing.
		bool plays_each_start( fullgame_screen_t& fixture ) {
			fullgame::FullgameScreen& screen = fixture.m_screen;
			Config&                   config = fixture.m_config;
			write_file( fixture.m_run_saves.file( "p2sr_containerride.sav" ), "save" );
			screen.open( );

			const bool new_game = screen.play( ) && screen.practice( ) &&
			                      fixture.take( ) == "start sp_a1_intro1;practice sp_a1_intro1;" &&
			                      fixture.m_log.m_run_modes == 1;
			screen.key( 72 );  // Enter: Play
			const bool enter = fixture.take( ) == "start sp_a1_intro1;";

			const bool container = screen.select_start( 1 ) &&
			                       text_is( config.text( fixture.m_start ), "container_ride" ) &&
			                       screen.view( ).m_start == 1 && screen.play( ) && screen.practice( ) &&
			                       fixture.take( ) == "load p2sr_containerride;practice load p2sr_containerride;";

			// no Vault save: the choice is off and says it is missing.
			const bool refused = !screen.select_start( 2 ) &&
			                     text_is( config.text( fixture.m_start ), "container_ride" ) &&
			                     !screen.view( ).m_starts[ 2 ].m_available &&
			                     std::strstr( screen.view( ).m_start_note, "Vault save is missing" ) != nullptr;

			// chosen before the save went away: Play says so and starts nothing.
			config.set_text( fixture.m_start, "vault" );
			const bool missing = !screen.play( ) && !screen.practice( ) && fixture.take( ).empty( );

			// once it is there, it loads.
			write_file( fixture.m_run_saves.file( "p2sr_vault.sav" ), "save" );
			const bool vault = screen.play( ) && fixture.take( ) == "load p2sr_vault;";

			return new_game && enter && container && refused && missing && vault;
		}

		// a chapter starts its first map, chapter 1 from the save; Solo Co-op starts a splitscreen game.
		bool plays_chapters_and_solo( fullgame_screen_t& fixture ) {
			fullgame::FullgameScreen& screen = fixture.m_screen;

			// a chapter starts on its first map; chapter 1 from the save.
			screen.select_category( static_cast< std::int32_t >( any_category( "sp_ch3" ) - fullgame::categories ) );
			const bool chapter = screen.play( ) && screen.practice( ) &&
			                     fixture.take( ) == "start sp_a2_sphere_peek;practice sp_a2_sphere_peek;";
			screen.select_category( static_cast< std::int32_t >( any_category( "sp_ch1" ) - fullgame::categories ) );
			const bool chapter_one = screen.play( ) && fixture.take( ) == "load p2sr_vault;";

			screen.select_category( static_cast< std::int32_t >( any_category( "solo" ) - fullgame::categories ) );
			const std::string solo_map =
			    fullgame::start_plan( *any_category( "solo" ), *fullgame::find_start_choice( "new_game" ) ).m_map;
			const bool solo = screen.play( ) && screen.practice( ) &&
			                  fixture.take( ) == "splitscreen " + solo_map + ";splitscreen practice " + solo_map + ";";
			screen.select_category( static_cast< std::int32_t >( any_category( "solo_c1" ) - fullgame::categories ) );
			const bool solo_course = screen.play( ) && fixture.take( ) == "splitscreen mp_coop_doors;";

			return chapter && chapter_one && solo && solo_course;
		}

		bool continue_keeps_mode( fullgame_screen_t& fixture ) {
			fullgame::FullgameScreen& screen = fixture.m_screen;

			// Continue loads the newest save in the mode the player is in.
			const std::size_t run_modes = fixture.m_log.m_run_modes;
			write_file( fixture.m_saves.file( "autosave.sav" ), "save" );
			screen.open( );
			const bool kept = screen.resume( ) && fixture.take( ) == "continue autosave;" &&
			                  fixture.m_log.m_run_modes == run_modes;

			return kept;
		}

		// Play starts each map or save in Run mode (Practice switches first, Continue keeps the mode). A missing save
		// can't be chosen, a chapter starts its first map as a run, and Solo Co-op starts a splitscreen game.
		bool test_fullgame_play( ) {
			fullgame_screen_t fixture;

			if( !fixture.install( ) )
				return false;

			// each step goes on from the one before.
			return plays_each_start( fixture ) && plays_chapters_and_solo( fixture ) && continue_keeps_mode( fixture );
		}

		// Play, Practice and Continue leave a run that is going alone, even on the map it is on: the pre-run check may
		// still hold what they ask for. the client ends the run once a new one's start worked.
		bool test_fullgame_play_leaves_run( ) {
			// a screen with a timer, a run save and a save of the game's. the screen stops the timer when it goes.
			fullgame::Timer   timer;
			fullgame_screen_t fixture;
			fixture.m_screen_timer = &timer;

			if( !fixture.install( ) || !timer.install( { &fixture.m_events, nullptr, &fixture.m_config, nullptr } ) )
				return false;

			write_file( fixture.m_run_saves.file( "p2sr_vault.sav" ), "save" );
			write_file( fixture.m_saves.file( "autosave.sav" ), "save" );
			fixture.m_config.set_text( fixture.m_start, "vault" );
			fullgame::FullgameScreen& screen = fixture.m_screen;
			screen.open( );

			// a run from the save goes on its map (the frame names no map, which would close the screen).
			fixture.m_events.dispatch( map_loaded_event_t{ "sp_a1_intro1" } );
			fixture.m_events.dispatch( level_start_event_t{ "sp_a1_intro1", 100 } );
			timer.start( 100 );
			game_state_t state{ };
			state.m_interval_per_tick = default_interval_per_tick;
			state.m_tick              = 400;
			fixture.m_events.dispatch( frame_event_t{ 1, 1.0f / 60.0f, &state } );
			const std::int32_t ticks = timer.ticks( );

			// each asks for its own start.
			const bool asked = screen.play( ) && screen.practice( ) && screen.resume( ) &&
			                   fixture.take( ) == "load p2sr_vault;practice load p2sr_vault;continue autosave;";
			const bool goes_on = timer.state( ) == timer::timer_state_t::running && timer.ticks( ) == ticks &&
			                     ticks == fullgame::find_start_choice( "vault" )->m_ticks + 300;

			screen.close( );
			timer.remove( );

			return asked && goes_on;
		}

		// every coop category (full game and course) goes to the coop lobby
		// on the run's map; without the lobby it says so and starts nothing.
		bool test_fullgame_coop_lobby( ) {
			fullgame_screen_t fixture;

			if( !fixture.install( ) || !fixture.m_screen.open( ) )
				return false;

			// each coop category goes to the lobby on its first map.
			bool every = true;

			for( const fullgame::category_t& category : fullgame::categories ) {
				if( !category.m_coop || category.m_session != fullgame::session_t::coop )
					continue;

				if( !fixture.m_config.set_text( fixture.m_category, category.m_id ) )
					return false;

				const bool        started  = fixture.m_screen.play( );
				const std::string expected = std::string( "lobby " ) + category.m_first_map + " (" + category.m_name +
				                             ");";
				every = every && started && fixture.take( ) == expected;
			}

			fixture.m_config.set_text( fixture.m_category, "coop_c2" );
			const bool practice = fixture.m_screen.practice( ) &&
			                      fixture.take( ) == "lobby practice mp_coop_fling_3 (Course 2: Mass and Velocity);";

			// no lobby: Play on a coop category fails, and nothing starts.
			fullgame_screen_t alone;

			const bool refused = alone.install( false ) && alone.m_config.set_text( alone.m_category, "coop_amc" ) &&
			                     !alone.m_screen.play( ) && alone.take( ).empty( );

			return every && practice && refused;
		}

		// what the practice action was asked: the map, " cm" in challenge mode.
		bool practice_start( void* context, const char* map, bool challenge ) {
			auto& log = *static_cast< std::string* >( context );
			log += map;
			log += challenge ? " cm;" : ";";

			return true;
		}

		// the Challenge mode switch starts maps in challenge mode, and is kept: a screen installed again starts with it
		// on. the log goes on from the starts before.
		bool challenge_switch_is_kept( Config& config, const practice::PracticeScreen::sources_t& sources,
		                               practice::PracticeScreen& screen, const std::string& log ) {
			const setting_id_t challenge = config.find( practice::PracticeScreen::challenge_setting );
			screen.set_challenge( true );
			const bool cm = challenge != invalid_setting && config.toggle( challenge ) &&
			                screen.start_map( "sp_a1_intro3" ) && log == "sp_a3_01;mp_coop_doors;sp_a1_intro3 cm;";
			screen.remove( );
			practice::PracticeScreen again;
			const bool               kept = again.install( sources ) && again.challenge( );
			again.set_challenge( false );
			const bool off = !config.toggle( challenge ) && again.start_map( "sp_a1_intro4" ) &&
			                 log == "sp_a3_01;mp_coop_doors;sp_a1_intro3 cm;sp_a1_intro4;";
			again.remove( );

			return cm && kept && off;
		}

		// it opens at the last map, keys move through it, Enter starts it in
		// practice, in challenge mode by default, and remembers it; no frame while closed.
		bool test_practice_screen( ) {
			// the screen with a log of its starts.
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

			// the Challenge mode switch is on until the player turns it off.
			const bool fresh = screen.challenge( );
			screen.set_challenge( false );

			// it opens at the last map.
			const setting_id_t last = config.find( practice::PracticeScreen::last_map_setting );
			config.set_text( last, "sp_a2_bts6" );
			const bool opened = screen.open( ) && ui.showing( practice::PracticeScreen::screen_id ) &&
			                    screen.chapter( ) == 4 &&
			                    screen.selected( ) == static_cast< std::int32_t >( game_index( "sp_a2_bts6" ) ) &&
			                    events.listener_count( event_t::frame ) == 1;
			screen.close( );
			const bool closed = !ui.showing( practice::PracticeScreen::screen_id ) &&
			                    events.listener_count( event_t::frame ) == 0;

			// Right: the next chapter's first map; Down and Up; Enter starts it.
			screen.open( );
			screen.key( 92 );
			const bool next = screen.chapter( ) == 5 &&
			                  screen.selected( ) == static_cast< std::int32_t >( game_index( "sp_a3_00" ) );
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
			const bool console = screen.start_map( "mp_coop_doors" ) && screen.chapter( ) == 9 &&
			                     !screen.start_map( "nope" ) && log == "sp_a3_01;mp_coop_doors;";

			return fresh && opened && closed && next && started && coop && escaped && console &&
			       challenge_switch_is_kept( config, sources, screen, log );
		}

		// a session started here comes back at its chamber: open_at selects the map, an unknown one keeps the last.
		bool test_practice_return( ) {
			// the screen with a log of its starts.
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

			if( !screen.install( sources ) )
				return false;

			config.set_text( config.find( practice::PracticeScreen::last_map_setting ), "sp_a1_intro3" );

			// open at once.
			const bool at = screen.open_at( "sp_a2_bts6" ) && screen.chapter( ) == 4 &&
			                screen.selected( ) == static_cast< std::int32_t >( game_index( "sp_a2_bts6" ) );
			screen.close( );

			// closing remembered the map it showed, so an unknown map opens there.
			const bool unknown = screen.open_at( "my_workshop_map" ) && screen.chapter( ) == 4 &&
			                     screen.selected( ) == static_cast< std::int32_t >( game_index( "sp_a2_bts6" ) ) &&
			                     std::strcmp( config.text( config.find( practice::PracticeScreen::last_map_setting ) ),
			                                  "sp_a2_bts6" ) == 0;
			screen.close( );

			screen.remove( );
			return at && unknown && log.empty( );
		}

		// what the partner card asked: the maps, the robot set, a revision.
		struct partner_card_t {
			std::string                    m_log;
			robot_t                        m_player{ robot_t::blue };
			recorded_partner::demo_state_t m_demo{ recorded_partner::demo_state_t::downloading };
			std::uint32_t                  m_revision{ };
			int                            m_retries{ };
			int                            m_partner_starts{ };
		};

		bool practice_nothing( void*, const char*, bool ) {
			return true;
		}

		bool start_card_partner( void* context, const char* ) {
			++static_cast< partner_card_t* >( context )->m_partner_starts;
			return true;
		}

		void retry_card_partner( void* context ) {
			auto& card = *static_cast< partner_card_t* >( context );
			++card.m_retries;
			card.m_demo = recorded_partner::demo_state_t::downloading;
		}

		bool partner_offered( void* ) {
			return true;
		}

		void card_partner_run( void* context, const char* map, practice::partner_run_t& run ) {
			auto& card = *static_cast< partner_card_t* >( context );
			card.m_log += std::string( map ) + ( run.m_player == robot_t::orange ? " orange;" : ";" );
			run.m_demo  = card.m_demo;
			run.m_ticks = 1054;
			copy_text( run.m_runners, "a & b (WR)" );
		}

		robot_t card_robot( void* context ) {
			return static_cast< partner_card_t* >( context )->m_player;
		}

		void set_card_robot( void* context, robot_t robot ) {
			static_cast< partner_card_t* >( context )->m_player = robot;
		}

		std::uint32_t card_revision( void* context ) {
			return static_cast< partner_card_t* >( context )->m_revision;
		}

		// the demo's states as the card words them.
		bool demo_states_worded( ) {
			using recorded_partner::demo_state_t;

			return text_is( practice::demo_text( demo_state_t::no_demo, robot_t::blue ),
			                "No demo of the blue robot" ) &&
			       text_is( practice::demo_text( demo_state_t::failed, robot_t::orange ), "Couldn't be downloaded" ) &&
			       text_is( practice::demo_text( demo_state_t::unknown, robot_t::orange ), "Waiting for the board" );
		}

		// the partner is picked by default and Enter starts with it; a failed demo takes the choice back until Retry
		// download asks again, and a new screen remembers it.
		bool start_choice_follows_demo( practice::PracticeScreen& screen, Events& events, partner_card_t& card,
		                                const practice::PracticeScreen::sources_t& sources ) {
			game_state_t state{ };
			const int    starts = card.m_partner_starts;
			screen.key( ui_key::enter );
			const bool with_partner = screen.start_with_partner( ) && card.m_partner_starts == starts + 1;
			card.m_demo             = recorded_partner::demo_state_t::failed;
			++card.m_revision;
			events.dispatch( frame_event_t{ 0, 0.016f, &state } );
			const bool failed = !screen.start_with_partner( ) && !screen.set_start_partner( true );
			screen.retry_partner( );
			const bool retried = card.m_retries == 1 &&
			                     screen.partner_run( ).m_demo == recorded_partner::demo_state_t::downloading &&
			                     screen.set_start_partner( true );

			// the start choice is remembered: a new screen starts with the partner too.
			screen.remove( );
			practice::PracticeScreen again;
			const bool               kept = again.install( sources ) && again.open_at( "mp_coop_doors" ) &&
			                  again.start_with_partner( );
			again.remove( );

			std::printf( "    practice partner choice: with %d failed %d retried %d kept %d\n", with_partner, failed,
			             retried, kept );

			return with_partner && failed && retried && kept;
		}

		// on a coop map with a recorded partner offered, the card shows
		// the partner's run, its time and its demo, You play sets the robot,
		// and the demo is shown again as its download goes.
		bool test_practice_partner_card( ) {
			// the screen, with a card that answers for the partner.
			Ui             ui;
			Config         config;
			Events         events;
			partner_card_t card;

			practice::PracticeScreen            screen;
			practice::PracticeScreen::sources_t sources{ };
			sources.m_ui                         = &ui;
			sources.m_config                     = &config;
			sources.m_events                     = &events;
			sources.m_actions                    = { &practice_nothing, &card };
			sources.m_actions.m_start_partner    = &start_card_partner;
			sources.m_actions.m_retry_partner    = &retry_card_partner;
			sources.m_actions.m_partner_offered  = &partner_offered;
			sources.m_actions.m_partner_run      = &card_partner_run;
			sources.m_actions.m_player_robot     = &card_robot;
			sources.m_actions.m_set_player_robot = &set_card_robot;
			sources.m_actions.m_partner_revision = &card_revision;

			if( !screen.install( sources ) )
				return false;

			// a single-player map asks nothing.
			config.set_text( config.find( practice::PracticeScreen::last_map_setting ), "sp_a1_intro3" );
			const bool single = screen.open( ) && card.m_log.empty( );

			// Doors: the WR's partner, downloading.
			const bool doors = screen.start_map( "mp_coop_doors", true ) && card.m_log == "mp_coop_doors;" &&
			                   text_is( screen.partner_run( ).m_runners, "a & b (WR)" ) &&
			                   screen.partner_run( ).m_ticks == 1054 &&
			                   screen.partner_run( ).m_demo == recorded_partner::demo_state_t::downloading;

			// You play Orange: asked again, for the other robot.
			screen.set_player_robot( robot_t::orange );
			const bool orange = card.m_player == robot_t::orange && screen.partner_run( ).m_player == robot_t::orange &&
			                    card.m_log == "mp_coop_doors;mp_coop_doors orange;";

			// frames ask again only once the revision moves.
			game_state_t state{ };
			screen.open( );
			card.m_log.clear( );
			events.dispatch( frame_event_t{ 0, 0.016f, &state } );
			const bool idle = card.m_log.empty( );
			card.m_demo     = recorded_partner::demo_state_t::ready;
			++card.m_revision;
			events.dispatch( frame_event_t{ 0, 0.016f, &state } );
			const bool ready = card.m_log == "mp_coop_doors orange;" &&
			                   screen.partner_run( ).m_demo == recorded_partner::demo_state_t::ready;

			const bool choice = start_choice_follows_demo( screen, events, card, sources );
			const bool words  = demo_states_worded( );
			std::printf(
			    "    practice partner card: single %d doors %d orange %d idle %d ready %d choice %d words %d\n", single,
			    doors, orange, idle, ready, choice, words );

			return single && doors && orange && idle && ready && choice && words;
		}

		// what the screen started and asked for.
		struct starts_t {
			std::string   m_log;
			int           m_asked{ };
			std::uint32_t m_revision{ };
		};

		bool log_start( void* context, const char*, bool challenge ) {
			static_cast< starts_t* >( context )->m_log += challenge ? "cm;" : "story;";
			return true;
		}

		bool log_partner_start( void* context, const char* ) {
			static_cast< starts_t* >( context )->m_log += "partner;";
			return true;
		}

		void ready_partner_run( void* context, const char*, practice::partner_run_t& run ) {
			++static_cast< starts_t* >( context )->m_asked;
			run.m_demo = recorded_partner::demo_state_t::ready;
		}

		std::uint32_t starts_revision( void* context ) {
			return static_cast< starts_t* >( context )->m_revision;
		}

		// what the Takeover block answers and was asked.
		struct takeover_answers_t {
			std::string   m_log;
			const char*   m_problem{ };
			std::uint32_t m_revision{ };
			bool          m_partner{ };
		};

		takeover_answers_t& answers_of( void* context ) {
			return *static_cast< takeover_answers_t* >( context );
		}

		void answer_takeover_run( void* context, const char*, bool partner, practice::takeover_run_t& run ) {
			takeover_answers_t& answers = answers_of( context );
			answers.m_partner           = partner;
			run.m_problem               = answers.m_problem;
			run.m_demo                  = answers.m_problem ? ghost::demo_state_t::failed : ghost::demo_state_t::ready;
		}

		bool log_takeover_start( void* context ) {
			answers_of( context ).m_log += "takeover;";
			return true;
		}

		bool log_map_start( void* context, const char*, bool ) {
			answers_of( context ).m_log += "map;";
			return true;
		}

		practice::practice_actions_t takeover_actions( takeover_answers_t& answers ) {
			practice::practice_actions_t actions{ };
			actions.m_context = &answers;
			actions.m_start   = &log_map_start;

			practice::takeover_actions_t& takeover = actions.m_takeover;
			takeover.m_offered                     = []( void* ) { return true; };
			takeover.m_look_away                   = []( void* ) {};
			takeover.m_run                         = &answer_takeover_run;
			takeover.m_start                       = &log_takeover_start;
			takeover.m_revision                    = []( void* context ) { return answers_of( context ).m_revision; };
			takeover.m_retry                       = []( void* context ) { answers_of( context ).m_log += "retry;"; };

			return actions;
		}

		// the Takeover block by its keys: the start with it and remembered, the point and the lead-in, all in the
		// shared settings. Start takes over as the map loads, and starts nothing while the run can't be played.
		bool test_practice_takeover( ) {
			Ui                 ui;
			Config             config;
			Events             events;
			takeover_answers_t answers;

			constexpr setting_choice_t points[]{ { "own", "Your point" }, { "2.10 Cube", "2.10 Cube" }, {} };
			const setting_id_t         point   = config.add( { takeover::point_setting, "client", "Practice", "Take over at", "",
			                                                   setting_type_t::choice, 0.0, 0.0, 0.0, "own", points, 2 } );
			const setting_id_t         lead_in = config.add( { takeover::lead_in_setting, "client", "Practice", "Lead-in", "",
			                                                   setting_type_t::decimal, 5.0, 0.0, 5.0, nullptr } );

			practice::PracticeScreen screen;

			if( !screen.install( { &ui, &config, &events, takeover_actions( answers ) } ) || !screen.open( ) )
				return false;

			// from the beginning first; T takes over, but not without challenge mode.
			screen.set_challenge( false );
			screen.key( ui_key::t );
			const bool needs_challenge = !screen.takeover( ).chosen( );
			screen.set_challenge( true );
			const bool off = !screen.takeover( ).chosen( ) && screen.start( ) && answers.m_log == "map;";
			screen.key( ui_key::t );
			const bool on = screen.takeover( ).chosen( ) &&
			                config.toggle( config.find( practice::TakeoverCard::start_setting ) );

			// the point stops at the list's end, the lead-in goes around.
			screen.key( ui_key::page_down );
			screen.key( ui_key::page_down );
			const bool picked = text_is( config.text( point ), "2.10 Cube" ) &&
			                    text_is( screen.takeover( ).point( ).m_value, "2.10 Cube" );
			screen.key( ui_key::l );
			const bool shortest = config.decimal( lead_in ) == 0.0f;
			screen.key( ui_key::l );
			const bool longer = config.decimal( lead_in ) == 0.1f &&
			                    screen.takeover( ).lead_in( ).row( ).m_number == 0.1f;

			answers.m_log.clear( );
			const bool started = screen.start( ) && answers.m_log == "map;takeover;";

			// its download failed: nothing starts, and D tries again.
			answers.m_problem = "The run's demo couldn't be downloaded.";
			++answers.m_revision;
			game_state_t state{ };
			events.dispatch( frame_event_t{ 0, 0.016f, &state } );
			answers.m_log.clear( );
			const bool refused = !screen.start( );
			screen.key( ui_key::d );
			const bool retried = answers.m_log == "retry;";

			std::printf( "    practice takeover: challenge %d off %d on %d point %d lead-in %d %d start %d %d %d\n",
			             needs_challenge, off, on, picked, shortest, longer, started, refused, retried );

			return needs_challenge && off && on && picked && shortest && longer && started && refused && retried &&
			       !answers.m_partner;
		}

		// a recorded partner plays only in challenge mode: with the switch off a
		// coop map starts alone by Start, Enter or Tab first, nothing asks for
		// the partner's demo, and the remembered choice comes back with the switch.
		bool test_practice_partner_needs_challenge( ) {
			// the screen with a partner offered and ready.
			Ui       ui;
			Config   config;
			Events   events;
			starts_t starts;

			practice::PracticeScreen            screen;
			practice::PracticeScreen::sources_t sources{ };
			sources.m_ui                         = &ui;
			sources.m_config                     = &config;
			sources.m_events                     = &events;
			sources.m_actions                    = { &log_start, &starts };
			sources.m_actions.m_start_partner    = &log_partner_start;
			sources.m_actions.m_partner_offered  = &partner_offered;
			sources.m_actions.m_partner_run      = &ready_partner_run;
			sources.m_actions.m_partner_revision = &starts_revision;

			if( !screen.install( sources ) )
				return false;

			// on, as it is at first: with the partner, then alone or with them, as chosen.
			const bool on = screen.open_at( "mp_coop_doors" ) && screen.start( ) && screen.set_start_partner( false ) &&
			                screen.start( ) && screen.set_start_partner( true ) && screen.start( ) &&
			                starts.m_log == "partner;cm;partner;";

			// off: always alone and out of challenge mode; the choice is kept.
			starts.m_log.clear( );
			starts.m_asked = 0;
			screen.set_challenge( false );
			const bool refused = !screen.start_with_partner( ) && screen.start( ) &&
			                     !screen.set_start_partner( true ) && screen.start( );
			screen.key( ui_key::tab );
			screen.key( ui_key::enter );
			const bool off = refused && !screen.start_with_partner( ) && starts.m_log == "story;story;story;" &&
			                 config.toggle( config.find( practice::PracticeScreen::with_partner_setting ) );
			game_state_t state{ };
			++starts.m_revision;
			events.dispatch( frame_event_t{ 0, 0.016f, &state } );
			screen.select_map( static_cast< std::int32_t >( game_index( "mp_coop_race_2" ) ) );
			const bool quiet = starts.m_asked == 0;

			// on again: the partner as it was, asked for now.
			starts.m_log.clear( );
			screen.set_challenge( true );
			const bool back = screen.start_with_partner( ) && starts.m_asked == 1 && screen.start( ) &&
			                  starts.m_log == "partner;";

			// a start with the partner is one in challenge mode, so the switch says so.
			screen.set_challenge( false );
			const bool agrees = screen.start_map( "mp_coop_doors", true ) && screen.challenge( ) &&
			                    starts.m_log == "partner;partner;";
			screen.remove( );

			if( !on || !off || !quiet || !back || !agrees )
				std::printf( "    practice partner needs challenge: on %d off %d (%s) quiet %d back %d agrees %d\n", on,
				             off, starts.m_log.c_str( ), quiet, back, agrees );

			return on && off && quiet && back && agrees;
		}

		// a client that notes what the Practice screen starts.
		struct first_start_t {
			std::string                    m_log;
			recorded_partner::demo_state_t m_demo;
			bool                           m_offered;

			bool start( const char*, bool challenge ) {
				m_log += challenge ? "alone cm;" : "alone;";
				return true;
			}

			bool start_partner( const char* ) {
				m_log += "partner;";
				return true;
			}

			bool partner_offered( ) {
				return m_offered;
			}

			void partner_run( const char*, practice::partner_run_t& run ) {
				run.m_demo = m_demo;
			}
		};

		// what Enter starts on Doors in a new player's Practice screen, with the partner's demo in this state.
		std::string first_start( recorded_partner::demo_state_t demo, bool offered ) {
			// a screen with nothing chosen yet.
			Ui            ui;
			Config        config;
			first_start_t starts{ { }, demo, offered };

			practice::PracticeScreen            screen;
			practice::PracticeScreen::sources_t sources{ };
			sources.m_ui                        = &ui;
			sources.m_config                    = &config;
			sources.m_actions.m_context         = &starts;
			sources.m_actions.m_start           = member_callback< &first_start_t::start >;
			sources.m_actions.m_start_partner   = member_callback< &first_start_t::start_partner >;
			sources.m_actions.m_partner_offered = member_callback< &first_start_t::partner_offered >;
			sources.m_actions.m_partner_run     = member_callback< &first_start_t::partner_run >;

			if( !screen.install( sources ) || !screen.open_at( "mp_coop_doors" ) )
				return "not open";

			screen.key( ui_key::enter );
			screen.remove( );

			return starts.m_log;
		}

		// a coop chamber starts with the recorded partner by default, also while its demo is on its way; without a
		// demo, or with a partner online, it starts without one.
		bool test_practice_partner_default( ) {
			using recorded_partner::demo_state_t;

			const bool with_partner = first_start( demo_state_t::unknown, true ) == "partner;" &&
			                          first_start( demo_state_t::downloading, true ) == "partner;" &&
			                          first_start( demo_state_t::ready, true ) == "partner;";
			const bool alone = first_start( demo_state_t::no_demo, true ) == "alone cm;" &&
			                   first_start( demo_state_t::failed, true ) == "alone cm;";
			const bool online = first_start( demo_state_t::ready, false ) == "alone cm;";

			return with_partner && alone && online;
		}

		// a session with a recorded partner, in which the player is Orange: what its settings are, and what the screen
		// over its pause menu starts.
		struct partner_session_t {
			std::string m_log;
			robot_t     m_player{ robot_t::orange };
			bool        m_paused{ true };

			bool start( const char* map, bool challenge ) {
				m_log += std::string( map ) + ( challenge ? " alone cm;" : " alone;" );
				return true;
			}

			bool start_partner( const char* map ) {
				m_log += std::string( map ) + ( m_player == robot_t::orange ? " as orange;" : " as blue;" );
				return true;
			}

			bool partner_offered( ) {
				return true;
			}

			void partner_run( const char*, practice::partner_run_t& run ) {
				run.m_demo = recorded_partner::demo_state_t::ready;
			}

			robot_t player_robot( ) {
				return m_player;
			}

			void set_player_robot( robot_t robot ) {
				m_player = robot;
			}

			bool paused( ) {
				return m_paused;
			}
		};

		practice::practice_actions_t session_actions( partner_session_t& session ) {
			practice::practice_actions_t actions{ };
			actions.m_context          = &session;
			actions.m_start            = member_callback< &partner_session_t::start >;
			actions.m_start_partner    = member_callback< &partner_session_t::start_partner >;
			actions.m_partner_offered  = member_callback< &partner_session_t::partner_offered >;
			actions.m_partner_run      = member_callback< &partner_session_t::partner_run >;
			actions.m_player_robot     = member_callback< &partner_session_t::player_robot >;
			actions.m_set_player_robot = member_callback< &partner_session_t::set_player_robot >;
			actions.m_paused           = member_callback< &partner_session_t::paused >;

			// a takeover is there, but not from here.
			actions.m_takeover.m_offered   = []( void* ) { return true; };
			actions.m_takeover.m_look_away = []( void* ) {};

			return actions;
		}

		// over the pause menu it shows the session's chamber and choices. what is changed there touches the partner in
		// play only once a chamber starts.
		bool test_practice_over_map( ) {
			// the player left the Practice screen's switches off, and its last map elsewhere.
			Ui                ui;
			Config            config;
			Events            events;
			partner_session_t session;
			const auto        timing = config.add( recorded_partner::timing_setting_info( ) );

			practice::PracticeScreen screen;

			if( !screen.install( { &ui, &config, &events, session_actions( session ) } ) )
				return false;

			const auto last         = config.find( practice::PracticeScreen::last_map_setting );
			const auto with_partner = config.find( practice::PracticeScreen::with_partner_setting );
			config.set_text( last, "sp_a1_intro3" );
			config.set_text( timing, "strict" );
			config.set_toggle( with_partner, false );
			config.set_toggle( config.find( practice::TakeoverCard::start_setting ), true );

			// it opens at the chamber, as it is played, without the takeover chosen at the main menu.
			const std::int32_t doors  = static_cast< std::int32_t >( game_index( "mp_coop_doors" ) );
			const bool         opened = screen.open_over_map( "mp_coop_doors" ) && screen.selected( ) == doors &&
			                    screen.start_with_partner( ) && screen.partner_run( ).m_player == robot_t::orange &&
			                    !screen.takeover( ).chosen( );

			// single player and a takeover don't start from here.
			screen.select_chapter( 0 );
			screen.key( ui_key::t );
			const bool refused = screen.selected( ) == doors && !screen.takeover( ).chosen( );

			// other choices, and Escape: nothing changed.
			screen.key( ui_key::p );
			screen.key( ui_key::e );
			screen.key( ui_key::tab );
			screen.key( ui_key::down );
			screen.key( ui_key::escape );
			const bool left = !screen.showing( ) && session.m_player == robot_t::orange && session.m_log.empty( ) &&
			                  text_is( config.text( timing ), "strict" ) &&
			                  text_is( config.text( last ), "sp_a1_intro3" ) && !config.toggle( with_partner );

			// it starts the next chamber as chosen, and then without the partner.
			screen.open_over_map( "mp_coop_doors" );
			screen.key( ui_key::p );
			screen.key( ui_key::e );
			screen.key( ui_key::down );
			screen.key( ui_key::enter );
			const bool started = session.m_log == "mp_coop_race_2 as blue;" &&
			                     text_is( config.text( timing ), "adaptive" ) &&
			                     text_is( config.text( last ), "mp_coop_race_2" );
			session.m_log.clear( );
			screen.key( ui_key::tab );
			screen.key( ui_key::enter );
			const bool alone = session.m_log == "mp_coop_race_2 alone cm;";

			// it stays while the map is paused, and goes with the pause.
			game_state_t state{ };
			copy_text( state.m_map, "mp_coop_doors" );
			events.dispatch( frame_event_t{ 0, 0.016f, &state } );
			const bool stays = screen.showing( );
			session.m_paused = false;
			events.dispatch( frame_event_t{ 0, 0.016f, &state } );
			const bool goes = !screen.showing( );

			std::printf( "    practice over a map: opened %d refused %d left %d started %d alone %d stays %d goes %d (%s)\n",
			             opened, refused, left, started, alone, stays, goes, session.m_log.c_str( ) );

			return opened && refused && left && started && alone && stays && goes;
		}

		constexpr test_t tests[]{
		    { "game maps", test_game_maps },
		    { "practice rows", test_practice_rows },
		    { "newest save", test_newest_save },
		    { "fullgame menu groups", test_menu_groups },
		    { "fullgame menu view", test_menu_view },
		    { "fullgame menu starts", test_menu_starts },
		    { "fullgame run saves", test_run_saves },
		    { "fullgame screen", test_fullgame_screen },
		    { "fullgame chapter setups page", test_fullgame_chapter_setups },
		    { "fullgame screen whole board", test_fullgame_whole_board },
		    { "fullgame stats", test_fullgame_stats },
		    { "fullgame screen plays and practices", test_fullgame_play },
		    { "fullgame screen play leaves the run alone", test_fullgame_play_leaves_run },
		    { "fullgame screen starts coop through the lobby", test_fullgame_coop_lobby },
		    { "practice screen", test_practice_screen },
		    { "practice screen return to its chamber", test_practice_return },
		    { "practice screen partner card", test_practice_partner_card },
		    { "practice screen takeover", test_practice_takeover },
		    { "practice partner needs challenge mode", test_practice_partner_needs_challenge },
		    { "practice partner by default", test_practice_partner_default },
		    { "practice screen over a map", test_practice_over_map },
		};
	}

	test_table_t menus_tests( ) noexcept {
		return make_table( tests );
	}
}

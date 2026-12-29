#include "config.h"
#include "display_format.h"
#include "events.h"
#include "files.h"
#include "fullgame/fullgame.h"
#include "fullgame/fullgame_screen.h"
#include "game_maps.h"
#include "elements/row_window.h"
#include "fullgame_test_support.h"
#include "screen_input.h"
#include "store.h"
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

		constexpr test_t tests[]{
		    { "game maps", test_game_maps },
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
		};
	}

	test_table_t menus_tests( ) noexcept {
		return make_table( tests );
	}
}

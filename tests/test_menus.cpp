#include "config.h"
#include "coop_lobby_test_support.h"
#include "display_format.h"
#include "elements/row_window.h"
#include "events.h"
#include "files.h"
#include "fullgame_screen_test_support.h"
#include "game_maps.h"
#include "screen_input.h"
#include "store.h"
#include "test_support.h"
#include "tests.h"
#include "text.h"
#include "ui.h"

#include <atomic>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <string>
#include <system_error>
#include <thread>
#include <utility>

namespace p2sr::tests {
	namespace {
		// the run's name as the coop lobby keeps it.
		char ( coop_lobby::CoopLobbyScreen::*g_campaign_name )[ 64 ]{ };
	}

	template struct private_member_t< g_campaign_name, &coop_lobby::CoopLobbyScreen::m_campaign_name >;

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

		// a run of a category, split after its first and second chapter.
		void record( Store& store, const char* id, attempt_result_t result, std::int32_t first, std::int32_t second ) {
			const fullgame::category_t& category = *fullgame::find_category( id, true );
			attempt_t                   attempt{ };
			copy_text( attempt.m_map, category.m_first_map );
			fullgame::store_category( category, attempt.m_category, sizeof( attempt.m_category ) );
			attempt.m_result = result;
			attempt.m_ticks  = second;
			split_t splits[ 2 ]{ { "Chapter 1", first }, { "Chapter 2", second } };
			store.record_attempt( attempt, splits, result == attempt_result_t::finished ? 2 : 0 );
		}

		// fills a store in folder: Single Player has two finished runs, one with a faster first split, and a reset;
		// Chapter 3 has one finished run.
		bool fill_store( Store& store, const char* folder ) {
			if( !store.open( folder ) )
				return false;

			record( store, "sp", attempt_result_t::finished, 6000, 10000 );
			record( store, "sp", attempt_result_t::finished, 5000, 10600 );
			record( store, "sp", attempt_result_t::reset, 0, 900 );
			record( store, "sp_ch3", attempt_result_t::finished, 2000, 3000 );
			store.close( );

			return store.open( folder );
		}

		// one of a test's own.
		struct fullgame_store_t {
			TempFolder m_folder{ "fullgame_menu" };
			Store      m_store;

			~fullgame_store_t( ) {
				m_store.close( );
			}

			bool fill( ) {
				return fill_store( m_store, m_folder.path( ) );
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

		// the screen over a store with the runs above.
		bool start_filled( fullgame_screen_t& fixture ) {
			return fill_store( fixture.m_store, fixture.m_folder.path( ) ) && fixture.start( );
		}

		// keys and groups: the screen opens on the timer's category, Left and
		// Right change the group, Up and Down the category (through the
		// timer's setting); Continue only with a save; no frame while closed.
		bool test_fullgame_screen( ) {
			fullgame_screen_t fixture;
			if( !start_filled( fixture ) )
				return false;

			// opens on the timer's category. a closed screen listens to no frames.
			fullgame::FullgameScreen&    screen  = fixture.m_screen;
			const fullgame::menu_view_t& card    = fixture.m_card;
			Events&                      events  = fixture.m_client.events( );
			const std::size_t            without = events.listener_count( event_t::frame );

			const bool opened = screen.open( ) && fixture.m_client.ui( ).showing( fullgame::FullgameScreen::screen_id ) &&
			                    events.listener_count( event_t::frame ) == without + 1 && card.m_group == 0 &&
			                    card.m_category == 0;
			const bool greyed = !card.m_has_continue && !screen.resume( );

			// the arrow keys move through groups and categories.
			screen.key( ui_key::right );  // Chapters, its first category
			const bool chapters = fixture.chose( fullgame::category_setting, "sp_ch1" ) && card.m_group == 1;
			screen.key( ui_key::down );  // Chapter 2
			screen.key( ui_key::down );  // Chapter 3
			const bool chapter = fixture.chose( fullgame::category_setting, "sp_ch3" ) && card.m_category_count == 9;
			screen.key( ui_key::right );  // Courses
			const bool courses = fixture.chose( fullgame::category_setting, "coop_c1" ) && card.m_group == 2;
			screen.key( ui_key::right );  // nothing past Courses
			screen.key( ui_key::up );     // nothing above the first
			const bool edges = fixture.chose( fullgame::category_setting, "coop_c1" );
			screen.select_group( 0 );
			screen.key( ui_key::escape );
			const bool closed = !fixture.m_client.ui( ).showing( fullgame::FullgameScreen::screen_id ) &&
			                    events.listener_count( event_t::frame ) == without;

			// a save shows up the next time it opens.
			write_file( fixture.m_saves.file( "autosave.sav" ), "save" );
			screen.open( );
			const bool resumable = card.m_has_continue && screen.resume( ) &&
			                       fixture.started( ) == "run: sv_bonus_challenge 0; load autosave";

			// a running map closes it.
			fixture.m_game.enter( "sp_a1_intro1" );
			fixture.m_client.frame( );
			const bool left = !screen.showing( ) && events.listener_count( event_t::frame ) == without;

			return opened && greyed && chapters && chapter && courses && edges && closed && resumable && left;
		}

		// is that chapter's page offering these setups?
		bool offers( const fullgame_screen_t& fixture, bool betsrighter, bool fly ) {
			return fixture.m_card.m_offers_betsrighter == betsrighter && fixture.m_card.m_offers_fly == fly;
		}

		// a chapter's setups are chosen on its page: which chapters offer which, the keys and the clicks, and the PB of
		// the chosen variant.
		bool test_fullgame_chapter_setups( ) {
			fullgame_screen_t fixture;
			if( !start_filled( fixture ) )
				return false;

			const Config&      config      = fixture.m_config;
			const setting_id_t betsrighter = config.find( fullgame::betsrighter_setting );
			const setting_id_t fly         = config.find( fullgame::fly_setting );

			// chapter 1, the full game and coop have none: their keys change nothing.
			fullgame::FullgameScreen&    screen = fixture.m_screen;
			const fullgame::menu_view_t& card   = fixture.m_card;
			bool                         none   = screen.open( );

			for( const char* id : { "sp", "sp_ch1", "coop_c1" } ) {
				fixture.choose( fullgame::category_setting, id );
				screen.open( );  // open already: shown again
				screen.key( ui_key::f );
				none = none && offers( fixture, false, false ) && !screen.select_betsrighter( 0 ) &&
				       !screen.select_fly( 0 );
			}

			// chapter 3 chooses betsrighter, with Tab or a click, and shows that variant's PB.
			fixture.choose( fullgame::category_setting, "sp_ch3" );
			screen.open( );
			const bool with = offers( fixture, true, false ) && card.m_betsrighter && !card.m_has_pb;

			screen.key( ui_key::tab );
			const bool without = !config.toggle( betsrighter ) && !card.m_betsrighter && card.m_has_pb;
			const bool clicked = screen.select_betsrighter( 1 ) && config.toggle( betsrighter );

			// chapter 9 chooses both.
			fixture.choose( fullgame::category_setting, "sp_ch9" );
			screen.open( );
			const bool nine = offers( fixture, true, true ) && config.toggle( fly );
			screen.key( ui_key::f );
			const bool grounded = !config.toggle( fly ) && !card.m_fly && config.toggle( betsrighter );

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
			for( int frame = 1; frame < 1000; ++frame ) {
				fixture.m_client.frame( );

				if( !fixture.m_board.m_loading )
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
			fixture.m_client.set_user_data( data.path( ) );
			fixture.m_screen.set_board_transport( &board_network_t::answer, &network );

			if( !start_filled( fixture ) || !fixture.m_screen.open( ) )
				return false;

			fullgame::FullgameScreen&     screen = fixture.m_screen;
			const fullgame::board_view_t& board  = fixture.m_board;
			screen.show_board( true );

			if( !board_in( fixture ) || !text_is( board.m_head, "150 runs from speedrun.com" ) )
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
			if( !start_filled( fixture ) || !fixture.m_screen.open( ) )
				return false;

			fullgame::FullgameScreen& screen = fixture.m_screen;
			char                      median[ 16 ]{ };
			display::format_time( 10300, median, sizeof( median ) );
			const attempts::stats_view_t& stats = ( screen.*g_stats ).view( );

			const bool single = text_is( stats.m_attempts, "3" ) && text_is( stats.m_finished, "2 / 3" ) &&
			                    text_is( stats.m_median, median ) && !stats.m_has_best;

			// they follow the selection: this chapter has none.
			screen.select_category( static_cast< std::int32_t >( any_category( "sp_ch3" ) - fullgame::categories ) );
			const bool chapter = text_is( stats.m_attempts, "0" );

			screen.key( ui_key::escape );

			return single && chapter && !screen.showing( );
		}

		// Play starts the chosen category with that command in Run mode, and Practice in Practice mode.
		bool starts_with( fullgame_screen_t& fixture, const std::string& command ) {
			const bool played    = fixture.m_screen.play( ) && fixture.started( ) == "run: " + command;
			const bool practised = fixture.m_screen.practice( ) && fixture.started( ) == "practice: " + command;

			return played && practised;
		}

		// New game and each run save, from Play, Practice and Enter; a missing save starts nothing.
		bool plays_each_start( fullgame_screen_t& fixture ) {
			fullgame::FullgameScreen&    screen = fixture.m_screen;
			const fullgame::menu_view_t& card   = fixture.m_card;
			write_file( fixture.m_run_saves.file( "p2sr_containerride.sav" ), "save" );
			screen.open( );

			const bool new_game = starts_with( fixture, "disconnect; map sp_a1_intro1" );
			screen.key( ui_key::enter );  // Play
			const bool enter = fixture.started( ) == "run: disconnect; map sp_a1_intro1";

			const bool container = screen.select_start( 1 ) && fixture.chose( fullgame::start_setting, "container_ride" ) &&
			                       card.m_start == 1 &&
			                       starts_with( fixture, "sv_bonus_challenge 0; load p2sr_containerride" );

			// no Vault save: the choice is off and says it is missing.
			const bool refused = !screen.select_start( 2 ) && fixture.chose( fullgame::start_setting, "container_ride" ) &&
			                     !card.m_starts[ 2 ].m_available &&
			                     std::strstr( card.m_start_note, "Vault save is missing" ) != nullptr;

			// chosen before the save went away: Play says so and starts nothing.
			fixture.choose( fullgame::start_setting, "vault" );
			const bool missing = !screen.play( ) && !screen.practice( ) && fixture.m_game.m_commands.empty( );

			// once it is there, it loads.
			write_file( fixture.m_run_saves.file( "p2sr_vault.sav" ), "save" );
			const bool vault = screen.play( ) && fixture.started( ) == "run: sv_bonus_challenge 0; load p2sr_vault";

			return new_game && enter && container && refused && missing && vault;
		}

		// a chapter starts its first map, chapter 1 from the save; Solo Co-op starts a splitscreen game.
		bool plays_chapters_and_solo( fullgame_screen_t& fixture ) {
			const std::string solo_map =
			    fullgame::start_plan( *any_category( "solo" ), *fullgame::find_start_choice( "new_game" ) ).m_map;

			const std::pair< const char*, std::string > starts[]{
			    { "sp_ch3", "disconnect; map sp_a2_sphere_peek" },
			    { "sp_ch1", "sv_bonus_challenge 0; load p2sr_vault" },
			    { "solo", "disconnect; ss_map " + solo_map },
			    { "solo_c1", "disconnect; ss_map mp_coop_doors" },
			};

			bool every = true;

			for( const auto& [ id, command ] : starts ) {
				const auto category = any_category( id ) - fullgame::categories;
				fixture.m_screen.select_category( static_cast< std::int32_t >( category ) );
				every = starts_with( fixture, command ) && every;
			}

			return every;
		}

		// Continue loads the newest save in the mode the player is in.
		bool continue_keeps_mode( fullgame_screen_t& fixture ) {
			write_file( fixture.m_saves.file( "autosave.sav" ), "save" );
			fixture.m_screen.open( );

			bool kept = true;

			for( const run_mode_t mode : { run_mode_t::practice, run_mode_t::run } ) {
				fixture.m_client.client( ).apply_mode( mode );
				const std::string expected{ mode == run_mode_t::run ? "run: " : "practice: " };

				kept = fixture.m_screen.resume( ) &&
				       fixture.started( ) == expected + "sv_bonus_challenge 0; load autosave" && kept;
			}

			return kept;
		}

		// Play starts each map or save in Run mode (Practice switches first, Continue keeps the mode). A missing save
		// can't be chosen, a chapter starts its first map as a run, and Solo Co-op starts a splitscreen game.
		bool test_fullgame_play( ) {
			fullgame_screen_t fixture;
			if( !start_filled( fixture ) )
				return false;

			// each step goes on from the one before.
			return plays_each_start( fixture ) && plays_chapters_and_solo( fixture ) && continue_keeps_mode( fixture );
		}

		// Play and Practice leave a run that is going alone until a new one's start worked, even on the map it is on, and
		// Continue goes on with it.
		bool test_fullgame_play_leaves_run( ) {
			// a run save and a save of the game's.
			fullgame_screen_t fixture;
			if( !fixture.start( ) )
				return false;

			write_file( fixture.m_run_saves.file( "p2sr_vault.sav" ), "save" );
			write_file( fixture.m_saves.file( "autosave.sav" ), "save" );
			fixture.choose( fullgame::start_setting, "vault" );
			fullgame::FullgameScreen& screen = fixture.m_screen;
			screen.open( );

			// a run from the save goes on its map (the frame names no map, which would close the screen).
			fullgame::Timer& timer  = fixture.m_client.get< fullgame::Timer >( );
			Events&          events = fixture.m_client.events( );
			events.dispatch( map_loaded_event_t{ "sp_a1_intro1" } );
			events.dispatch( level_start_event_t{ "sp_a1_intro1", 100 } );
			timer.start( 100 );
			fixture.m_game.m_state.m_interval_per_tick = default_interval_per_tick;
			fixture.m_game.m_state.m_tick              = 400;
			fixture.m_client.frame( );

			const std::int32_t ticks   = fullgame::find_start_choice( "vault" )->m_ticks + 300;
			const auto         goes_on = [ & ]( ) {
                return timer.state( ) == timer::timer_state_t::running && timer.ticks( ) == ticks;
			};

			// the game takes no command, so nothing starts.
			fixture.m_game.m_takes_commands = false;
			const bool failed               = !screen.play( ) && goes_on( ) && !screen.practice( ) && goes_on( );

			fixture.m_game.m_takes_commands = true;
			const bool continued            = screen.resume( ) && goes_on( );
			const bool ended                = screen.play( ) && timer.state( ) == timer::timer_state_t::idle;

			return failed && continued && ended;
		}

		// the coop lobby goes in, over the log's session.
		void add_lobby( TestClient& client, lobby_log_t& log ) {
			coop_lobby::CoopLobbyScreen::sources_t sources{ };
			sources.m_ui      = &client.ui( );
			sources.m_actions = log.actions( );

			client.get< coop_lobby::CoopLobbyScreen >( ).install( sources );
			pretend_there< coop_lobby::CoopLobbyScreen >( client );
		}

		// the lobby was opened on that category's first map, as a campaign run of its name.
		bool lobby_opened_on( const fullgame_screen_t& fixture, lobby_log_t& log, const char* id ) {
			const auto&                 lobby    = fixture.m_client.get< coop_lobby::CoopLobbyScreen >( );
			const fullgame::category_t& category = *any_category( id );
			const std::string           hosted   = std::exchange( log.m_log, { } );

			return lobby.showing( ) && hosted == std::string{ "host:" } + category.m_first_map + ":campaign " &&
			       text_is( lobby.*g_campaign_name, category.m_name );
		}

		// every coop category (full game and course) goes to the coop lobby
		// on the run's map; without the lobby it says so and starts nothing.
		bool test_fullgame_coop_lobby( ) {
			lobby_log_t       log;
			fullgame_screen_t fixture;
			if( !start_filled( fixture ) || !fixture.m_screen.open( ) )
				return false;

			// no lobby: Play on a coop category fails, and nothing starts.
			fullgame::FullgameScreen& screen = fixture.m_screen;
			fixture.choose( fullgame::category_setting, "coop_amc" );
			const bool refused = !screen.play( );

			// each coop category goes to the lobby on its first map.
			add_lobby( fixture.m_client, log );
			bool every = true;

			for( const fullgame::category_t& category : fullgame::categories ) {
				if( !category.m_coop || category.m_session != fullgame::session_t::coop )
					continue;

				fixture.choose( fullgame::category_setting, category.m_id );
				every = fixture.chose( fullgame::category_setting, category.m_id ) && screen.play( ) &&
				        lobby_opened_on( fixture, log, category.m_id ) && every;
			}

			fixture.choose( fullgame::category_setting, "coop_c2" );
			const bool practice = screen.practice( ) && lobby_opened_on( fixture, log, "coop_c2" ) &&
			                      fixture.m_client.client( ).mode( ) == run_mode_t::practice;

			return refused && every && practice && fixture.m_game.m_commands.empty( );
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

	const add_tests_t add{ tests };
}

#include "config.h"
#include "menus/menu_model.h"
#include "menus/menu_screen.h"
#include "store.h"

#include "test_support.h"
#include "tests.h"
#include "text.h"
#include "ui.h"
#include "workshop/workshop_run.h"

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

namespace p2sr::tests {
	namespace {
		// a store in a temp folder with a few attempts, read back after the
		// worker wrote them.
		struct menu_store_t {
			TempFolder m_folder{ "menu" };
			Store      m_store;

			~menu_store_t( ) {
				m_store.close( );
			}

			void record( const char* map, attempt_result_t result, std::int32_t ticks, std::int64_t at,
			             const char* category = "cm" ) {
				attempt_t attempt{ };
				copy_text( attempt.m_map, map );
				copy_text( attempt.m_category, category );
				attempt.m_result     = result;
				attempt.m_ticks      = ticks;
				attempt.m_started_at = at;
				m_store.record_attempt( attempt, nullptr, 0 );
			}

			bool fill( ) {
				if( !m_store.open( m_folder.path( ) ) )
					return false;

				record( "sp_a1_intro4", attempt_result_t::finished, 640, 1000 );
				record( "sp_a1_intro4", attempt_result_t::finished, 637, 1100 );
				record( "sp_a1_intro2", attempt_result_t::reset, 300, 1200 );
				record( "sp_a1_intro2", attempt_result_t::finished, 572, 1300 );
				record( "sp_a1_intro2", attempt_result_t::finished, 565, 1400 );
				m_store.close( );

				return m_store.open( m_folder.path( ) );
			}
		};

		// Recent PBs opens a chamber from each row, so a workshop map's newer PB gets none.
		bool menu_view_without_workshop( ) {
			menu_store_t store;

			if( !store.fill( ) )
				return false;

			store.record( "workshop/42/a_map", attempt_result_t::finished, 900, 1500, workshop::category );
			store.m_store.close( );

			menu::menu_view_t view{ };
			pb_t              newest{ };
			const bool        stored = store.m_store.open( store.m_folder.path( ) ) &&
			                    store.m_store.recent_pbs( &newest, 1 ) == 1 &&
			                    std::strcmp( newest.m_map, "workshop/42/a_map" ) == 0;
			menu::build_view( store.m_store, "", 1600, no_time, view );

			return stored && view.m_recent_count == 2 &&
			       std::strcmp( view.m_recent[ 0 ].m_name, "Portal Carousel" ) == 0 &&
			       std::strcmp( view.m_recent[ 1 ].m_name, "Smooth Jazz" ) == 0;
		}

		// no chamber to continue, or one without a WR: dashes.
		bool menu_view_without_times( Store& store ) {
			menu::menu_view_t view{ };

			// nothing to continue, and no WR yet.
			menu::build_view( store, "", 0, no_time, view );
			const bool empty = !view.m_has_continue && std::strcmp( view.m_gap, "\xE2\x80\x94" ) == 0 &&
			                   view.m_recent_count == 2;
			// a chamber, but still no WR.
			menu::build_view( store, "sp_a1_intro2", 0, no_time, view );
			const bool unknown = std::strcmp( view.m_world_record, "\xE2\x80\x94" ) == 0 &&
			                     std::strcmp( view.m_gap, "\xE2\x80\x94" ) == 0;

			return empty && unknown;
		}

		bool menu_view_with_board_times( Store& store ) {
			menu::menu_view_t view{ };

			// the player's board PBs: Portal Carousel's 9.00 (540
			// ticks) beats the local 9.41 and is the card's PB and gap;
			// Portal Gun has only a board time.
			const board_pb_t pbs[]{ { "sp_a1_intro2", 540, 1700000000 }, { "sp_a1_intro3", 400, 1700000000 } };
			store.set_board_pbs( "cm", pbs, 2 );
			menu::build_view( store, "sp_a1_intro2", 1400 + 125, 530, view );
			const bool board = std::strcmp( view.m_pb, "9.00" ) == 0 && std::strcmp( view.m_gap, "+0.17" ) == 0 &&
			                   view.m_gap_behind && std::strcmp( view.m_attempts, "3" ) == 0;

			// a chamber with only a board time.
			menu::build_view( store, "sp_a1_intro3", 0, no_time, view );
			const bool board_only = view.m_has_continue && std::strcmp( view.m_pb, "6.66" ) == 0 &&
			                        std::strcmp( view.m_attempts, "0" ) == 0;

			// Portal Carousel's local PBs are slower than its board time,
			// so Recent PBs leaves them out; Smooth Jazz's newest stays.
			const bool beaten = view.m_recent_count == 1 &&
			                    std::strcmp( view.m_recent[ 0 ].m_name, "Smooth Jazz" ) == 0;

			// a board time slower than the local PB: the local PB shows, its
			// gain measured against the better of the board time and the PB before.
			const board_pb_t slower[]{ { "sp_a1_intro2", 566, 1700000000 } };
			store.set_board_pbs( "cm", slower, 1 );
			menu::build_view( store, "sp_a1_intro2", 1400 + 125, 530, view );
			const bool local = std::strcmp( view.m_pb, "9.41" ) == 0 && view.m_recent_count == 2 &&
			                   std::strcmp( view.m_recent[ 0 ].m_time, "9.41" ) == 0 &&
			                   std::strcmp( view.m_recent[ 0 ].m_delta, "-0.02" ) == 0;

			return board && board_only && beaten && local;
		}

		bool test_menu_view( ) {
			menu_store_t store;

			if( !store.fill( ) )
				return false;

			// Portal Carousel: PB 9.41 over 3 attempts, against a WR of 8.83 (530 ticks).
			menu::menu_view_t view{ };
			menu::build_view( store.m_store, "sp_a1_intro2", 1400 + 125, 530, view );
			const bool card = view.m_has_continue && std::strcmp( view.m_continue_name, "Portal Carousel" ) == 0 &&
			                  std::strcmp( view.m_continue_detail,
			                               "Challenge mode \xC2\xB7 Chapter 1 \xC2\xB7 last attempt 2 min ago" ) == 0 &&
			                  std::strcmp( view.m_pb, "9.41" ) == 0 &&
			                  std::strcmp( view.m_world_record, "8.83" ) == 0 &&
			                  std::strcmp( view.m_gap, "+0.58" ) == 0 && view.m_gap_behind && std::strcmp( view.m_attempts, "3" ) == 0;

			// recent PBs, newest first, with what each one improved and when:
			// one row per chamber, its newest PB.
			const bool recent = view.m_recent_count == 2 &&
			                    std::strcmp( view.m_recent[ 0 ].m_name, "Portal Carousel" ) == 0 &&
			                    std::strcmp( view.m_recent[ 0 ].m_time, "9.41" ) == 0 &&
			                    std::strcmp( view.m_recent[ 0 ].m_delta, "-0.12" ) == 0 &&
			                    std::strcmp( view.m_recent[ 0 ].m_map, "sp_a1_intro2" ) == 0 &&
			                    std::strcmp( view.m_recent[ 0 ].m_number, "02" ) == 0 &&
			                    std::strcmp( view.m_recent[ 0 ].m_ago, "1 min ago" ) == 0 &&
			                    view.m_recent[ 1 ].m_index == 1 &&
			                    std::strcmp( view.m_recent[ 1 ].m_name, "Smooth Jazz" ) == 0 &&
			                    std::strcmp( view.m_recent[ 1 ].m_delta, "-0.05" ) == 0;
			if( !recent )
				std::printf( "  recent: %zu, %s / %s\n", view.m_recent_count, view.m_recent[ 0 ].m_ago,
				             view.m_recent[ 1 ].m_name );

			return card && recent && menu_view_without_workshop( ) && menu_view_without_times( store.m_store ) &&
			       menu_view_with_board_times( store.m_store );
		}

		// what the menu asked the client to do.
		struct menu_actions_log_t {
			std::string m_log;
			run_mode_t  m_mode{ run_mode_t::run };
			Events*     m_events{ };

			static void log_text( void* context, const std::string& text ) {
				static_cast< menu_actions_log_t* >( context )->m_log += text;
			}

			static bool resume( void* context, const char* map ) {
				log_text( context, std::string( "resume:" ) + map + " " );
				return true;
			}

			// only settings has a screen to open.
			static bool open( void* context, const char* screen ) {
				log_text( context, std::string( "open:" ) + screen + " " );
				return std::strcmp( screen, "settings" ) == 0;
			}

			static void set_mode( void* context, run_mode_t mode ) {
				menu_actions_log_t& log = *static_cast< menu_actions_log_t* >( context );
				log.m_log += mode == run_mode_t::practice ? "mode:practice " : "mode:run ";

				// tell the menu, as the client would.
				const run_mode_t before = log.m_mode;
				log.m_mode              = mode;
				log.m_events->dispatch( mode_changed_event_t{ mode, before } );
			}

			static void quit( void* context ) {
				log_text( context, "quit " );
			}

			menu::menu_actions_t actions( ) {
				menu::menu_actions_t out{ };
				out.m_context  = this;
				out.m_resume   = resume;
				out.m_open     = open;
				out.m_set_mode = set_mode;
				out.m_quit     = quit;

				return out;
			}
		};

		// the menu comes and goes with the game's own, and its pictures with it.
		bool menu_shows_at_game_menu( Ui& ui, Config& config, Events& events, menu::MenuScreen& screen ) {
			// a CM map loads, then the game returns to its menu: the menu shows
			// and offers that chamber; a map that isn't CM isn't remembered.
			events.dispatch( map_loaded_event_t{ "sp_a1_intro2" } );
			events.dispatch( map_loaded_event_t{ "sp_a2_bts6" } );

			// back at the game's menu.
			game_state_t state{ };
			events.dispatch( frame_event_t{ 1, 0.0f, &state } );
			const bool shown = screen.showing( ) && ui.showing( menu::MenuScreen::screen_id ) &&
			                   screen.view( ).m_has_continue &&
			                   std::strcmp( screen.view( ).m_continue_name, "Portal Carousel" ) == 0;

			// the pictures behind it start at the Continue chamber and drift.
			const ChamberBackdrop& backdrop = screen.backdrop( );

			const bool pictures = std::strcmp( backdrop.shown( ), "sp_a1_intro2" ) == 0 && backdrop.cycling( ) &&
			                      backdrop.motion( backdrop.front( ) ) != 0;
			// in a map the menu and its pictures stop.
			std::snprintf( state.m_map, sizeof( state.m_map ), "sp_a1_intro2" );
			events.dispatch( frame_event_t{ 2, 0.0f, &state } );
			const bool hidden = !screen.showing( ) && !ui.showing( menu::MenuScreen::screen_id ) &&
			                    !backdrop.cycling( ) && backdrop.motion( 0 ) == 0 && backdrop.motion( 1 ) == 0;

			// with the cycling setting off the menu comes back to one still picture.
			const setting_id_t cycle = config.find( menu::MenuScreen::cycle_pictures_setting );
			config.set_toggle( cycle, false );
			state.m_map[ 0 ] = '\0';
			events.dispatch( frame_event_t{ 3, 0.0f, &state } );
			const bool still = cycle != invalid_setting && screen.showing( ) && !backdrop.cycling( ) &&
			                   backdrop.motion( backdrop.front( ) ) == 0 &&
			                   std::strcmp( backdrop.shown( ), "sp_a1_intro2" ) == 0;

			return shown && pictures && hidden && still;
		}

		// the keys walk the entries and the Continue card, and run them.
		bool menu_keys_navigate( menu::MenuScreen& screen ) {
			// Up stops at the top, Down walks to Quit and stops, Right and Left
			// reach the Continue card and come back.
			screen.key( 91 );
			const bool top = screen.focus( ) == menu::entry_t::challenge_mode;

			for( int press = 0; press < 8; ++press )
				screen.key( 93 );

			const bool bottom = screen.focus( ) == menu::entry_t::quit;

			// the Workshop entry, which doesn't show, is passed over both ways.
			for( int press = 0; press < 3; ++press )
				screen.key( 91 );

			const bool passed = screen.focus( ) == menu::entry_t::practice;
			screen.key( 92 );
			const bool card = screen.focus( ) == menu::entry_t::resume;
			screen.key( 93 );
			const bool stays = screen.focus( ) == menu::entry_t::resume;
			screen.key( 72 );  // Enter on the card resumes
			// Left goes back to the entries.
			screen.key( 90 );
			const bool back = screen.focus( ) == menu::entry_t::challenge_mode;
			// open two screens and switch the mode there and back.
			screen.key( 72 );   // Challenge Mode: not there yet
			screen.key( 107 );  // F1: settings
			screen.key( 70 );   // Tab: practice
			const bool practice = screen.mode( ) == run_mode_t::practice;
			screen.key( 70 );

			return top && bottom && passed && card && stays && back && practice;
		}

		bool menu_quit_asks_first( menu::MenuScreen& screen, const menu_actions_log_t& log ) {
			// Quit asks first: Escape or another entry drops the
			// question, a second press quits.
			screen.activate( menu::entry_t::quit );
			const bool asked = screen.confirming_quit( ) && log.m_log.find( "quit" ) == std::string::npos;
			screen.key( 81 );
			const bool dropped = !screen.confirming_quit( );
			screen.activate( menu::entry_t::quit );
			screen.key( 91 );
			const bool moved = !screen.confirming_quit( ) && log.m_log.find( "quit" ) == std::string::npos;
			// a second press quits.
			screen.activate( menu::entry_t::quit );
			screen.activate( menu::entry_t::quit );

			return asked && dropped && moved;
		}

		// keyboard navigation, actions, the mode switch, remembering the last
		// chamber and showing at the game's menu, without a device.
		bool test_menu_screen( ) {
			menu_store_t store;

			if( !store.fill( ) )
				return false;

			Ui                 ui;
			Config             config;
			Events             events;
			menu_actions_log_t log;
			log.m_events = &events;
			menu::MenuScreen            screen;
			menu::MenuScreen::sources_t sources{ };
			sources.m_ui      = &ui;
			sources.m_store   = &store.m_store;
			sources.m_config  = &config;
			sources.m_events  = &events;
			sources.m_actions = log.actions( );

			if( !screen.install( sources ) ||
			    config.find( menu::MenuScreen::last_chamber_setting ) == invalid_setting ||
			    screen.view( ).m_has_continue )
				return false;

			// the steps, in the order a player would take them.
			const bool shown  = menu_shows_at_game_menu( ui, config, events, screen );
			const bool walked = menu_keys_navigate( screen );
			const bool asked  = menu_quit_asks_first( screen, log );

			// after the startup film its parts take a second to come.
			screen.hold( );
			const float arriving = screen.arrive( );

			// every action reached the client once, in order.
			const std::string expected =
			    "resume:sp_a1_intro2 open:challenge_mode open:settings mode:practice mode:run quit ";
			if( log.m_log != expected )
				std::printf( "  got: %s\n", log.m_log.c_str( ) );

			screen.remove( );

			return shown && walked && asked && arriving > 1.0f && log.m_log == expected && screen.mode( ) == run_mode_t::run &&
			       events.listener_count( event_t::frame ) == 0;
		}

		// a PB whose run is deleted while the menu is open leaves Recent PBs.
		bool test_menu_deleted_run( ) {
			menu_store_t store;
			if( !store.m_store.open( store.m_folder.path( ) ) )
				return false;

			store.record( "sp_a1_intro2", attempt_result_t::finished, 600, 1000 );
			flush( store.m_store );

			Ui                          ui;
			Events                      events;
			menu::MenuScreen            screen;
			menu::MenuScreen::sources_t sources{ };
			sources.m_ui     = &ui;
			sources.m_store  = &store.m_store;
			sources.m_events = &events;

			// up at the game's menu, with the PB.
			const game_state_t state{ };
			if( !screen.install( sources ) )
				return false;

			events.dispatch( frame_event_t{ 1, 0.01f, &state } );
			const bool listed = screen.showing( ) && screen.view( ).m_recent_count == 1;

			// its run goes.
			run_t run{ };
			store.m_store.runs( "sp_a1_intro2", "cm", &run, 1 );
			store.m_store.forget_run( run.m_id );
			flush( store.m_store );
			events.dispatch( frame_event_t{ 2, 0.01f, &state } );
			const bool gone = screen.view( ).m_recent_count == 0;
			screen.remove( );

			// a menu that isn't open has no parts to bring after the startup film.
			screen.hold( );
			return listed && gone && screen.arrive( ) == 0.0f;
		}

		// what the import offer's buttons asked for.
		struct import_answers_t {
			std::string m_log;

			menu::import_offer_t offer( ) {
				menu::import_offer_t out;
				out.m_sar        = true;
				out.m_context    = this;
				out.m_import_sar = []( void* context ) {
					static_cast< import_answers_t* >( context )->m_log += "sar ";
				};

				out.m_import_livesplit = []( void* context ) {
					static_cast< import_answers_t* >( context )->m_log += "livesplit ";
				};

				return out;
			}
		};

		// after answering: a fresh config is offered SAR, and remembers the answer.
		bool import_offer_dismissed( menu::MenuScreen& screen, menu::MenuScreen::sources_t& sources,
		                             import_answers_t& answers ) {
			const menu::import_offer_t offer = answers.offer( );

			// a fresh config: SAR is offered; Escape is Not now and imports nothing.
			Config fresh;
			sources.m_config = &fresh;

			if( !screen.install( sources ) )
				return false;

			const bool with_sar = screen.offer_imports( offer ) &&
			                      std::strstr( screen.offer_text( ), "SAR" ) != nullptr;

			// after the startup film the offer comes last: Escape doesn't answer it unseen.
			screen.hold( );
			screen.key( 81 );
			const bool unseen = screen.offering( );
			screen.arrive( );

			screen.key( 81 );
			const bool dismissed = !screen.offering( ) && answers.m_log == "livesplit ";

			// an answer after that does nothing.
			screen.answer_offer( menu::offer_answer_t::sar );
			const bool late = answers.m_log == "livesplit ";
			screen.remove( );

			// the next start remembers it (a later install, the same config).
			if( !screen.install( sources ) )
				return false;

			const bool remembered = screen.import_offered( ) && !screen.offer_imports( offer );
			screen.remove( );

			return with_sar && unseen && dismissed && late && remembered;
		}

		bool test_menu_import_offer( ) {
			Ui                         ui;
			Config                     config;
			Events                     events;
			import_answers_t           answers;
			const menu::import_offer_t offer = answers.offer( );

			// a menu on a config that was never offered anything.
			menu::MenuScreen            screen;
			menu::MenuScreen::sources_t sources{ };
			sources.m_ui     = &ui;
			sources.m_config = &config;
			sources.m_events = &events;

			if( !screen.install( sources ) || screen.import_offered( ) || screen.offering( ) )
				return false;

			// nothing to offer: no card, and the next start asks again.
			const bool nothing = !screen.offer_imports( { true, nullptr, nullptr, &answers } ) && !screen.offering( ) &&
			                     !screen.import_offered( );

			// no SAR setup found: only LiveSplit.
			menu::import_offer_t without = offer;
			without.m_sar                = false;
			const bool livesplit_only    = screen.offer_imports( without ) && screen.offering( ) &&
			                            screen.import_offered( ) &&
			                            std::strstr( screen.offer_text( ), "SAR" ) == nullptr;

			// once: it isn't offered again, even with a SAR setup.
			const bool once = !screen.offer_imports( offer );
			screen.answer_offer( menu::offer_answer_t::livesplit );
			const bool answered = !screen.offering( ) && answers.m_log == "livesplit ";
			screen.remove( );

			return nothing && livesplit_only && once && answered && import_offer_dismissed( screen, sources, answers );
		}

		constexpr test_t tests[]{
		    { "menu view", test_menu_view },
		    { "menu screen", test_menu_screen },
		    { "menu deleted run", test_menu_deleted_run },
		    { "menu import offer", test_menu_import_offer },
		};
	}

	test_table_t menu_screen_tests( ) noexcept {
		return make_table( tests );
	}
}

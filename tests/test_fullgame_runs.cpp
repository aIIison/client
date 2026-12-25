#include "config.h"
#include "events.h"
#include "fullgame/fullgame_screen.h"
#include "http.h"
#include "screen_input.h"
#include "store.h"
#include "test_support.h"
#include "tests.h"
#include "text.h"
#include "ui.h"

#include <cstdint>
#include <cstdio>
#include <string>

// the Full game screen's list of finished runs, and deleting one of them.

namespace p2sr::tests {
	namespace {
		// 2026-10-18 20:07 UTC.
		constexpr std::int64_t first_start{ 1792354020 };

		// the screen over a store of its own, on Single Player.
		struct runs_screen_t {
			TempFolder               m_folder{ "fullgame_runs" };
			TempFolder               m_user_data{ "fullgame_runs_data" };
			Store                    m_store;
			Ui                       m_ui;
			Config                   m_config;
			Events                   m_events;
			int                      m_started{ };  // Play's
			fullgame::FullgameScreen m_screen;

			~runs_screen_t( ) {
				m_screen.remove( );
				m_store.close( );
			}

			static bool start( void* context, const char*, bool ) {
				++static_cast< runs_screen_t* >( context )->m_started;
				return true;
			}

			// speedrun.com can't be reached here.
			static os::http_response_t no_network( void*, const os::http_request_t& ) {
				os::http_response_t response;
				response.m_status = os::http_status_t::network_error;

				return response;
			}

			bool install( ) {
				m_screen.set_board_transport( &no_network, nullptr );
				m_config.add( { fullgame::category_setting, "client", "Fullgame", "Category", "", setting_type_t::text, 0.0,
				                0.0, 0.0, fullgame::default_category } );

				fullgame::FullgameScreen::sources_t sources{ };
				sources.m_ui                = &m_ui;
				sources.m_store             = &m_store;
				sources.m_config            = &m_config;
				sources.m_events            = &m_events;
				sources.m_user_data         = m_user_data.path( );
				sources.m_actions.m_start   = &start;
				sources.m_actions.m_context = this;

				return m_store.open( m_folder.path( ) ) && m_screen.install( sources );
			}

			// a finished run of a category, that many hours after the first.
			void record( const char* id, std::int32_t ticks, std::int64_t hours ) {
				const fullgame::category_t& category = *fullgame::find_category( id, true );
				attempt_t                   attempt{ };
				copy_text( attempt.m_map, category.m_first_map );
				fullgame::store_category( category, attempt.m_category, sizeof( attempt.m_category ),
				                          fullgame::chapter_setup( category, true, true ) );
				attempt.m_ticks      = ticks;
				attempt.m_started_at = first_start + hours * 3600;

				const split_t splits[]{ { "Chapter 1", ticks / 2 }, { "Chapter 2", ticks } };
				m_store.record_attempt( attempt, splits, 2 );
			}

			// the queued writes land, and the screen has a frame.
			void frame( ) {
				std::string        body;
				std::int64_t       fetched_at{ };
				const game_state_t state{ };
				m_store.cached_response( "flush", body, fetched_at );
				m_events.dispatch( frame_event_t{ 1, 0.01f, &state } );
			}

			// "59:01.60 PB, 1:02:00.00": the rows that are there, the selected one in brackets.
			std::string list( ) const {
				const fullgame::run_rows_t& rows = m_screen.runs( );
				std::string                 text;

				for( std::size_t index = 0; index < rows.m_count; ++index ) {
					const fullgame::run_row_t& row = rows.m_rows[ index ];
					if( row.m_gone )
						continue;

					text += text.empty( ) ? "" : ", ";
					const bool selected = row.m_index == m_screen.selected_run( );
					text += selected ? "[" + std::string{ row.m_time } + "]" : std::string{ row.m_time };
					text += row.m_pb ? " PB" : "";
				}

				return text;
			}

			bool shows( const char* expected ) const {
				return text_is( list( ).c_str( ), expected );
			}
		};

		// three runs of 10, 20 and 30 minutes.
		bool open_with_runs( runs_screen_t& fixture ) {
			if( !fixture.install( ) )
				return false;

			fixture.record( "sp", 30 * 3600, 0 );
			fixture.record( "sp", 10 * 3600, 5 );
			fixture.record( "sp", 20 * 3600, 9 );
			fixture.frame( );

			return fixture.m_screen.open( );
		}

		// fastest first, with times and dates as the client shows them everywhere.
		bool test_list( ) {
			runs_screen_t fixture;
			if( !open_with_runs( fixture ) )
				return false;

			const fullgame::run_rows_t& rows  = fixture.m_screen.runs( );
			const bool                  dated = text_is( rows.m_rows[ 0 ].m_date, "2026-10-19 01:07" ) &&
			                   text_is( rows.m_rows[ 2 ].m_date, "2026-10-18 20:07" );
			const bool listed = rows.m_left == 3 && fixture.shows( "10:00.00 PB, 20:00.00, 30:00.00" );

			// a category without a run, and one with its own.
			fixture.record( "sp_ch2", 6000, 1 );
			fixture.frame( );
			fixture.m_screen.key( ui_key::right );
			const bool none = rows.m_left == 0 && rows.m_count == 0;
			fixture.m_screen.key( ui_key::down );

			return dated && listed && none && fixture.shows( "1:40.00 PB" );
		}

		// Delete asks; the answer changes the PB, the sum of best and the attempts with the list.
		bool test_delete( ) {
			runs_screen_t fixture;
			if( !open_with_runs( fixture ) )
				return false;

			// nothing is selected at first, so Delete has nothing to ask about.
			fullgame::FullgameScreen& screen = fixture.m_screen;
			screen.key( ui_key::del );
			const bool quiet = !screen.asks_delete( );

			screen.key( ui_key::page_down );
			screen.key( ui_key::del );
			const bool asked = screen.asks_delete( ) && fixture.shows( "[10:00.00] PB, 20:00.00, 30:00.00" );
			fixture.frame( );
			const bool waits = screen.asks_delete( ) && screen.runs( ).m_left == 3;

			screen.key( ui_key::del );
			const bool closed = !screen.asks_delete( );
			fixture.frame( );

			// the row stays as a folded one, so the others keep their elements.
			const fullgame::menu_view_t& view = screen.view( );
			const bool                   gone = fixture.shows( "[20:00.00] PB, 30:00.00" ) && screen.runs( ).m_count == 3 &&
			                  screen.runs( ).m_rows[ 0 ].m_gone && screen.runs( ).m_left == 2;

			return quiet && asked && waits && closed && gone && text_is( view.m_pb, "20:00.00" ) &&
			       text_is( view.m_sum_of_best, "20:00.00" ) && view.m_attempts == 2;
		}

		// Cancel and Escape change nothing; Escape closes the question before the screen.
		bool test_keep( ) {
			runs_screen_t fixture;
			if( !open_with_runs( fixture ) )
				return false;

			fullgame::FullgameScreen& screen = fixture.m_screen;
			screen.ask_delete( 1 );
			const bool asked = screen.asks_delete( );
			screen.keep_asked( );
			const bool cancelled = !screen.asks_delete( );

			// an answer without a question does nothing.
			screen.delete_asked( );
			fixture.frame( );

			screen.ask_delete( 1 );
			screen.key( ui_key::escape );
			fixture.frame( );
			const bool escaped = !screen.asks_delete( ) && screen.showing( ) &&
			                     fixture.shows( "10:00.00 PB, [20:00.00], 30:00.00" );

			// Enter doesn't start a run over the open question.
			screen.ask_delete( 1 );
			screen.key( ui_key::enter );
			const bool held = fixture.m_started == 0 && screen.asks_delete( );
			screen.key( ui_key::escape );
			screen.key( ui_key::enter );
			const bool plays = fixture.m_started == 1;
			screen.key( ui_key::escape );

			return asked && cancelled && escaped && held && plays && !screen.showing( ) && screen.runs( ).m_left == 3;
		}

		// the list changes under the question: it goes on with its own run, or closes.
		bool test_question_and_changes( ) {
			runs_screen_t fixture;
			if( !open_with_runs( fixture ) )
				return false;

			// a faster run ends while it asks about the 20 minutes: those go, whatever row they are in by now.
			fullgame::FullgameScreen& screen = fixture.m_screen;
			screen.ask_delete( 1 );
			fixture.record( "sp", 5 * 3600, 20 );
			fixture.frame( );

			const bool asks_still = screen.asks_delete( );
			screen.delete_asked( );
			fixture.frame( );
			const bool right_run = screen.runs( ).m_left == 3 && fixture.list( ).find( "20:00.00" ) == std::string::npos;

			// deleted from elsewhere.
			const std::int32_t row = screen.selected_run( );
			screen.ask_delete( row );
			fixture.m_store.forget_run( screen.runs( ).m_rows[ static_cast< std::size_t >( row ) ].m_id );
			fixture.frame( );
			const bool closed = !screen.asks_delete( );
			screen.delete_asked( );
			fixture.frame( );
			const bool none_more = screen.runs( ).m_left == 2;

			// another category, the board and closing the screen close it.
			screen.key( ui_key::page_down );
			screen.key( ui_key::del );
			const bool asks_again = screen.asks_delete( );
			screen.key( ui_key::down );
			const bool category = !screen.asks_delete( ) && screen.selected_run( ) == -1;
			screen.key( ui_key::up );
			screen.key( ui_key::page_down );
			screen.key( ui_key::del );
			screen.close( );
			screen.open( );
			const bool reopened = !screen.asks_delete( );
			screen.key( ui_key::del );
			screen.show_board( true );
			const bool board = screen.board_shown( ) && !screen.asks_delete( );
			screen.key( ui_key::del );

			return asks_still && right_run && closed && none_more && asks_again && category && reopened && board &&
			       !screen.asks_delete( );
		}

		// Page Up and Page Down stop at the ends and step over a deleted run; the last one's deletion empties the list.
		bool test_keys( ) {
			runs_screen_t fixture;
			if( !open_with_runs( fixture ) )
				return false;

			fullgame::FullgameScreen& screen = fixture.m_screen;
			screen.key( ui_key::page_up );
			screen.key( ui_key::page_up );
			const bool first = screen.selected_run( ) == 0;

			screen.key( ui_key::page_down );
			screen.key( ui_key::del );
			screen.key( ui_key::del );
			fixture.frame( );
			screen.key( ui_key::page_up );
			const bool over = screen.selected_run( ) == 0;
			screen.key( ui_key::page_down );
			screen.key( ui_key::page_down );
			const bool last = fixture.shows( "10:00.00 PB, [30:00.00]" );

			// from the bottom up, until none is left.
			for( int run = 0; run < 2; ++run ) {
				screen.key( ui_key::del );
				screen.key( ui_key::del );
				fixture.frame( );
			}

			const fullgame::menu_view_t& view = screen.view( );
			return first && over && last && screen.runs( ).m_left == 0 && screen.selected_run( ) == -1 && !view.m_has_pb &&
			       !view.m_has_sum_of_best && view.m_attempts == 0;
		}

		// a PB from the boards that is faster than every run here is no row's.
		bool test_imported_pb( ) {
			runs_screen_t fixture;
			if( !open_with_runs( fixture ) )
				return false;

			splits_import_t import{ };
			copy_text( import.m_source, "livesplit" );
			copy_text( import.m_map, fullgame::find_category( "sp", true )->m_first_map );
			fullgame::store_category( *fullgame::find_category( "sp", true ), import.m_category, sizeof( import.m_category ) );
			import.m_pb_ticks = 9 * 3600;
			fixture.m_store.import_splits( import, { }, { }, { } );
			fixture.frame( );

			return text_is( fixture.m_screen.view( ).m_pb, "9:00.00" ) && fixture.shows( "10:00.00, 20:00.00, 30:00.00" );
		}

		// more runs than the list holds, deleted one after another.
		bool test_many( ) {
			runs_screen_t fixture;
			if( !fixture.install( ) )
				return false;

			for( std::int32_t run = 0; run < 150; ++run )
				fixture.record( "sp", 3600 * ( 200 - run ), run );

			fixture.frame( );
			fullgame::FullgameScreen& screen = fixture.m_screen;
			screen.open( );
			screen.key( ui_key::page_down );
			const bool full = screen.runs( ).m_left == 64;

			// the fastest goes each time, and the PB is the next.
			bool right = true;
			for( std::int32_t run = 0; run < 100 && right; ++run ) {
				if( screen.selected_run( ) < 0 )
					screen.key( ui_key::page_down );

				screen.key( ui_key::del );
				screen.key( ui_key::del );
				fixture.frame( );
				right = screen.runs( ).m_left == ( run < 86 ? 64 : 149 - run ) && screen.view( ).m_attempts == 149 - run;
			}

			return full && right;
		}

		constexpr test_t tests[]{
		    { "fullgame_runs_list", test_list },
		    { "fullgame_runs_delete", test_delete },
		    { "fullgame_runs_keep", test_keep },
		    { "fullgame_runs_question_and_changes", test_question_and_changes },
		    { "fullgame_runs_keys", test_keys },
		    { "fullgame_runs_imported_pb", test_imported_pb },
		    { "fullgame_runs_many", test_many },
		};
	}

	test_table_t fullgame_runs_tests( ) noexcept {
		return make_table( tests );
	}
}

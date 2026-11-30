#include "events.h"
#include "game_state.h"
#include "menu_cursor.h"
#include "tests.h"
#include "ui.h"
#include "ui_backend.h"

#include <cstring>

namespace p2sr::tests {
	namespace {

		// a stand-in for the UI: whether a screen is open, and how often the
		// cursor asked.
		struct screens_t {
			bool m_open{ };
			int  m_asked{ };
		};

		bool screen_open( void* context ) {
			auto* screens = static_cast< screens_t* >( context );
			++screens->m_asked;
			return screens->m_open;
		}

		bool test_menu_cursor_step( ) {
			return menu_cursor_step( false, false ) == menu_cursor_step_t::keep && menu_cursor_step( true, false ) == menu_cursor_step_t::show &&
			       menu_cursor_step( true, true ) == menu_cursor_step_t::keep && menu_cursor_step( false, true ) == menu_cursor_step_t::release;
		}

		// screens opening and closing over frames: the cursor shows once when
		// the first opens, stays while one is open and goes back once.
		bool test_menu_cursor_transitions( ) {
			constexpr bool               wanted[]{ false, true, true, true, false, false, true, false };
			constexpr menu_cursor_step_t expected[]{
			    menu_cursor_step_t::keep,
			    menu_cursor_step_t::show,
			    menu_cursor_step_t::keep,
			    menu_cursor_step_t::keep,
			    menu_cursor_step_t::release,
			    menu_cursor_step_t::keep,
			    menu_cursor_step_t::show,
			    menu_cursor_step_t::release,
			};
			bool shown = false;
			for( std::size_t index = 0; index < sizeof( wanted ); ++index ) {
				const menu_cursor_step_t step = menu_cursor_step( wanted[ index ], shown );
				if( step != expected[ index ] )
					return false;
				if( step != menu_cursor_step_t::keep )
					shown = step == menu_cursor_step_t::show;
			}

			return !shown;
		}

		// every client screen takes mouse input while it is open (ui.h), so
		// the client asks the UI whether any screen is open: opening one is
		// enough.
		bool test_menu_cursor_screens( ) {
			Ui ui;
			if( !ui.add_screen( "cursor_test", "screens/test/missing.rml" ) || !ui.open( "cursor_test" ) )
				return false;

			return UiBackend::instance( ).wants_input( );
		}

		// without the game's input system it stays off, says why, and asks
		// nothing more on later frames.
		bool test_menu_cursor_fail_closed( ) {
			if( !MenuCursor::supported( ) )
				return false;

			Events     events;
			MenuCursor cursor;
			screens_t  screens;
			if( cursor.install( events, nullptr, nullptr ) || !cursor.install( events, &screen_open, &screens ) )
				return false;

			char status[ 160 ];
			cursor.status( status, sizeof( status ) );
			if( std::strcmp( status, "the game's" ) != 0 )
				return false;

			game_state_t state{ };
			events.dispatch( frame_event_t{ 0, 1.0f / 60.0f, &state } );
			if( screens.m_asked != 1 || cursor.shown( ) || cursor.problem( ) )
				return false;

			screens.m_open = true;
			events.dispatch( frame_event_t{ 1, 1.0f / 60.0f, &state } );
			if( screens.m_asked != 2 || cursor.shown( ) || !cursor.problem( ) )
				return false;

			events.dispatch( frame_event_t{ 2, 1.0f / 60.0f, &state } );
			cursor.status( status, sizeof( status ) );
			if( screens.m_asked != 2 || std::strncmp( status, "unavailable, ", 13 ) != 0 )
				return false;

			cursor.remove( );
			events.dispatch( frame_event_t{ 3, 1.0f / 60.0f, &state } );
			cursor.status( status, sizeof( status ) );
			return screens.m_asked == 2 && std::strcmp( status, "unavailable, the input system's InputStackSystemVersion001 wasn't found" ) == 0;
		}

		constexpr test_t tests[]{
		    { "menu cursor step", test_menu_cursor_step },
		    { "menu cursor transitions", test_menu_cursor_transitions },
		    { "menu cursor screens", test_menu_cursor_screens },
		    { "menu cursor fail closed", test_menu_cursor_fail_closed },
		};
	}

	// frontend tests go here, in this file only.
	test_table_t frontend_tests( ) noexcept {
		return make_table( tests );
	}
}

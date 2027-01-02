#include "menu_cursor.h"

#include "boards/playback.h"
#include "client/client_dll.h"
#include "console.h"
#include "console/console.h"
#include "frontend_interface.h"
#include "game_modules.h"
#include "inputsystem/input_stack.h"
#include "inputsystem/input_system.h"
#include "linux_build.h"
#include "loading/loading_screen.h"
#include "raw_input.h"
#include "ui_backend.h"
#include "vgui/surface.h"
#include "window.h"

#include <cstddef>
#include <cstdio>

namespace p2sr {

	menu_cursor_step_t menu_cursor_step( bool wanted, bool shown ) noexcept {
		if( wanted == shown )
			return menu_cursor_step_t::keep;

		return wanted ? menu_cursor_step_t::show : menu_cursor_step_t::release;
	}

	MenuCursor::MenuCursor( ) : SelfAdding{ "menu_cursor", stage_t::loading } {
	}

	MenuCursor::~MenuCursor( ) {
		remove( );
	}

	// without it the game's own input context hides the OS cursor at the menu.
	void MenuCursor::install( ) {
		m_problem = nullptr;
		listen< &MenuCursor::on_frame >( );
	}

	bool MenuCursor::wanted( ) const {
		if( !UiBackend::instance( ).wants_input( ) )
			return false;

		// a load keeps the game's cursor, unless there is something to click: its Leave button, or the console over it.
		const loading::LoadingScreen& loading = get< loading::LoadingScreen >( );
		const bool                    clicks  = loading.can_leave( ) || get< console::Console >( ).over_loading( );
		if( loading.covering( ) && !clicks )
			return false;

		// so does a demo with its UI or its playback bar hidden, unless it asks "Leave the demo?".
		const boards::PlaybackControls& playback = get< boards::PlaybackControls >( );

		return !playback.bar_out_of_sight( ) || playback.asking( );
	}

	void MenuCursor::keep_cursor( ) noexcept {
		auto* const input = frontend::find_interface< sdk::IInputSystem >( sdk::input_system( ) );
		if( input )
			os::keep_window_cursor( &reinterpret_cast< sdk::CInputSystem* >( input )->m_hCursor );
	}

	void MenuCursor::remove( ) {
		// the client shuts down as the process exits, when the input system may be gone, so it isn't called
		// here.
		os::keep_window_cursor( nullptr );
	}

	// the game puts all of its contexts on the stack while it starts, before any client screen opens, so
	// ours is on top. it takes them off only at shutdown.
	bool MenuCursor::connect( ) noexcept {
		// the game's stack, and our context on it.
		m_input_stack = frontend::find_interface< sdk::IInputStackSystem >( sdk::input_system( ) );
		if( !m_input_stack ) {
			m_problem = "the input system's InputStackSystemVersion001 wasn't found";
			return false;
		}

		if constexpr( os::linux_build ) {
			if( !connect_launcher( ) )
				return false;
		}
		else
			keep_cursor( );

		m_input_context = m_input_stack->PushInputContext( );
		if( !m_input_context ) {
			m_input_stack = nullptr;
			m_problem     = "the input system didn't give it an input context";

			return false;
		}

		// a new context starts out enabled, and this one only is while a screen is open.
		m_input_stack->SetCursorVisible( m_input_context, true );
		m_input_stack->SetMouseCapture( m_input_context, false );
		m_input_stack->EnableInputContext( m_input_context, false );

		// for its IN_ClearStates, which enable( ) calls.
		m_client = frontend::find_interface< sdk::IBaseClientDLL >( sdk::client( ) );

		return true;
	}

	bool MenuCursor::connect_launcher( ) noexcept {
		m_input_system = frontend::find_interface< sdk::IInputSystem >( sdk::input_system( ) );
		m_surface      = frontend::find_interface< sdk::ISurface >( sdk::vgui_surface( ) );

		if( !m_input_system )
			m_problem = "the input system's InputSystemVersion001 wasn't found";
		else if( !m_surface )
			m_problem = "the game's VGUI_Surface031 wasn't found";

		return !m_problem;
	}

	void MenuCursor::enable( bool enabled ) noexcept {
		if( !m_input_context )
			return;

		m_input_stack->EnableInputContext( m_input_context, enabled );

		// the game's menus tell the launcher only when they change their mind, so it gets their last word back here.
		if( m_surface && !enabled && !m_surface->IsCursorVisible( ) )
			m_input_system->HideCursor( );

		// the game's mouse look doesn't know that the cursor was free. it would take its distance from the
		// window's centre as a turn, and the view would snap. IN_ClearStates throws that away and puts the
		// cursor back in the centre.
		if( m_client )
			m_client->IN_ClearStates( );
	}

	std::string MenuCursor::status( ) const {
		if( m_problem )
			return std::string{ "menu cursor: unavailable, " } + m_problem;

		if( !works( ) )
			return "menu cursor: not installed";

		return std::string{ "menu cursor: " } + ( m_shown ? "shown for a client screen" : "the game's" ) +
		       os::cursor_state( );
	}

	void MenuCursor::on_frame( const frame_event_t& ) {
		if( m_problem )
			return;

		// most frames end here, after one call and a compare.
		const menu_cursor_step_t step = menu_cursor_step( wanted( ), m_shown );
		if( step == menu_cursor_step_t::keep ) {
			// Linux: one of the game's menus that closes under a client screen hides the cursor.
			if( m_shown && m_input_system )
				m_input_system->ShowCursor( );

			return;
		}

		// the first screen that wants the cursor connects it.
		if( !m_input_context && !connect( ) ) {
			console_print( "[p2sr] menu cursor unavailable: %s\n", m_problem );
			return;
		}

		const bool show = step == menu_cursor_step_t::show;
		enable( show );

		if( show && m_input_system )
			m_input_system->ShowCursor( );

		m_shown = show;
		console_detail( show ? "[p2sr] menu cursor: shown\n" : "[p2sr] menu cursor: back to the game\n" );
	}

}

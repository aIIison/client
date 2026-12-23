#include "menu_cursor.h"

#include "callback.h"
#include "console.h"
#include "engine_signatures.h"
#include "frontend_interface.h"
#include "interfaces/client.h"
#include "interfaces/input_stack.h"

#include <cstddef>
#include <cstdio>

namespace p2sr {

	menu_cursor_step_t menu_cursor_step( bool wanted, bool shown ) noexcept {
		if( wanted == shown )
			return menu_cursor_step_t::keep;

		return wanted ? menu_cursor_step_t::show : menu_cursor_step_t::release;
	}

	MenuCursor::~MenuCursor( ) {
		remove( );
	}

	bool MenuCursor::install( Events& events, wanted_fn_t wanted, void* context ) {
		if( !wanted )
			return false;

		remove( );

		m_events         = &events;
		m_wanted         = wanted;
		m_wanted_context = context;
		m_problem        = nullptr;
		events.add_listener< frame_event_t >( member_callback< &MenuCursor::on_frame >, this );

		return true;
	}

	void MenuCursor::remove( ) {
		// the client shuts down as the process exits, when the input system may be gone, so it isn't called
		// here.
		if( m_events )
			m_events->remove_listeners( this );

		m_events         = nullptr;
		m_wanted         = nullptr;
		m_wanted_context = nullptr;
	}

	// the game puts all of its contexts on the stack while it starts, before any client screen opens, so
	// ours is on top. it takes them off only at shutdown.
	bool MenuCursor::connect( ) noexcept {
		// the game's stack, and our context on it.
		const game::engine_signatures_t& engine = game::portal2_engine_signatures( );
		m_input_stack = frontend::find_interface< sdk::IInputStackSystem >( engine.input_system_module );
		if( !m_input_stack ) {
			m_problem = "the input system's InputStackSystemVersion001 wasn't found";
			return false;
		}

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

		// the client's IN_ClearStates, which enable( ) calls when the game has it.
		m_client = engine.client_clear_input_slot
		               ? frontend::find_interface< sdk::IBaseClientDLL >( engine.client_module )
		               : nullptr;

		return true;
	}

	void MenuCursor::enable( bool enabled ) noexcept {
		if( !m_input_context )
			return;

		m_input_stack->EnableInputContext( m_input_context, enabled );

		// the game's mouse look doesn't know that the cursor was free. it would take its distance from the
		// window's centre as a turn, and the view would snap. IN_ClearStates throws that away and puts the
		// cursor back in the centre.
		if( m_client )
			m_client->IN_ClearStates( );
	}

	void MenuCursor::status( char* buffer, std::size_t size ) const noexcept {
		if( !buffer || size == 0 )
			return;

		if( m_problem )
			std::snprintf( buffer, size, "unavailable, %s", m_problem );
		else if( !m_events )
			std::snprintf( buffer, size, "not installed" );
		else
			std::snprintf( buffer, size, "%s", m_shown ? "shown for a client screen" : "the game's" );
	}

	void MenuCursor::on_frame( const frame_event_t& ) {
		if( m_problem )
			return;

		// most frames end here, after one call and a compare.
		const menu_cursor_step_t step = menu_cursor_step( m_wanted( m_wanted_context ), m_shown );
		if( step == menu_cursor_step_t::keep )
			return;

		// the first screen that wants the cursor connects it.
		if( !m_input_context && !connect( ) ) {
			console_print( "[p2sr] menu cursor unavailable: %s\n", m_problem );
			return;
		}

		const bool show = step == menu_cursor_step_t::show;
		enable( show );
		m_shown = show;
		console_detail( show ? "[p2sr] menu cursor: shown\n" : "[p2sr] menu cursor: back to the game\n" );
	}

}

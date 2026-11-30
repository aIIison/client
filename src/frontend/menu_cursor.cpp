#include "menu_cursor.h"

#include "abi.h"
#include "console.h"
#include "engine_signatures.h"
#include "frontend_interface.h"
#include "frontend_signatures.h"
#include "vmt.h"

#include <cstddef>
#include <cstdio>

namespace p2sr {

	namespace {

		using push_fn_t   = void*(P2SR_THISCALL*)( void* self );
		using toggle_fn_t = void( P2SR_THISCALL* )( void* self, void* context, bool value );

		template < typename fn_t >
		fn_t stack_call( void* input_stack, std::size_t slot ) noexcept {
			return vfunc< fn_t >( input_stack, static_cast< std::ptrdiff_t >( slot ) );
		}

	}

	menu_cursor_step_t menu_cursor_step( bool wanted, bool shown ) noexcept {
		if( wanted == shown )
			return menu_cursor_step_t::keep;

		return wanted ? menu_cursor_step_t::show : menu_cursor_step_t::release;
	}

	bool MenuCursor::supported( ) noexcept {
		const game::frontend_signatures_t& names = game::portal2_frontend_signatures( );
		return names.input_stack_interface && names.input_stack_push_slot && names.input_stack_enable_slot && names.input_stack_set_cursor_visible_slot &&
		       names.input_stack_set_mouse_capture_slot;
	}

	MenuCursor::~MenuCursor( ) {
		remove( );
	}

	bool MenuCursor::install( Events& events, wanted_fn_t wanted, void* context ) {
		if( !supported( ) || !wanted )
			return false;
		remove( );
		m_events         = &events;
		m_wanted         = wanted;
		m_wanted_context = context;
		m_problem        = nullptr;
		events.add_listener< frame_event_t >( &on_frame, this );
		return true;
	}

	void MenuCursor::remove( ) {
		// the input system isn't called here: the client shuts down when the
		// process exits, after the game unloaded it.
		if( m_events )
			m_events->remove_listeners( this );
		m_events         = nullptr;
		m_wanted         = nullptr;
		m_wanted_context = nullptr;
		m_input_stack    = nullptr;
		m_input_context  = nullptr;
		m_shown          = false;
	}

	// the input stack and our context on it, pushed once: every context the
	// game pushes is pushed while it starts, before the first frame, so ours
	// is the topmost and the game's pops (at shutdown) never meet it first
	// mid-session.
	bool MenuCursor::connect( ) noexcept {
		const game::engine_signatures_t&   engine = game::portal2_engine_signatures( );
		const game::frontend_signatures_t& names  = game::portal2_frontend_signatures( );
		m_input_stack                             = frontend::create_interface( engine.input_system_module, names.input_stack_interface );
		if( !m_input_stack ) {
			m_problem = "the input system's InputStackSystemVersion001 wasn't found";
			return false;
		}

		m_input_context = stack_call< push_fn_t >( m_input_stack, names.input_stack_push_slot )( m_input_stack );
		if( !m_input_context ) {
			m_input_stack = nullptr;
			m_problem     = "the input system didn't give it an input context";
			return false;
		}

		// a new context is enabled with the arrow cursor and no capture; it
		// is switched on only while a screen is open.
		stack_call< toggle_fn_t >( m_input_stack, names.input_stack_set_cursor_visible_slot )( m_input_stack, m_input_context, true );
		stack_call< toggle_fn_t >( m_input_stack, names.input_stack_set_mouse_capture_slot )( m_input_stack, m_input_context, false );
		stack_call< toggle_fn_t >( m_input_stack, names.input_stack_enable_slot )( m_input_stack, m_input_context, false );
		return true;
	}

	void MenuCursor::enable( bool enabled ) noexcept {
		if( !m_input_context )
			return;

		const game::frontend_signatures_t& names = game::portal2_frontend_signatures( );
		stack_call< toggle_fn_t >( m_input_stack, names.input_stack_enable_slot )( m_input_stack, m_input_context, enabled );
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

	void MenuCursor::on_frame( void* context, const frame_event_t& ) {
		auto* cursor = static_cast< MenuCursor* >( context );
		if( cursor->m_problem )
			return;

		// the per-frame cost: one call and a compare of two bools.
		const menu_cursor_step_t step = menu_cursor_step( cursor->m_wanted( cursor->m_wanted_context ), cursor->m_shown );
		if( step == menu_cursor_step_t::keep )
			return;

		if( !cursor->m_input_context && !cursor->connect( ) ) {
			console_print( "[p2sr] menu cursor unavailable: %s\n", cursor->m_problem );
			return;
		}

		const bool show = step == menu_cursor_step_t::show;
		cursor->enable( show );
		cursor->m_shown = show;
		console_print( show ? "[p2sr] menu cursor: shown\n" : "[p2sr] menu cursor: back to the game\n" );
	}

}

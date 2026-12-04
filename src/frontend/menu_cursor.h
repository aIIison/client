#pragma once

#include "events.h"

#include <cstddef>
#include <cstdint>

namespace p2sr {

	// what the menu cursor does on a frame.
	enum class menu_cursor_step_t : std::uint8_t {
		keep,     // nothing changed
		show,     // a client screen wants the mouse: show the cursor
		release,  // none does any more: hand the cursor back to the game
	};

	// the step for a frame: wanted is true while a client screen takes mouse
	// input, shown while the client's cursor is on.
	menu_cursor_step_t menu_cursor_step( bool wanted, bool shown ) noexcept;

	namespace sdk {
		class IInputStackSystem;
	}

	// menu_cursor: the OS cursor in the client's menus. Portal 2 decides the
	// cursor through the input system's stack of input contexts: the topmost
	// enabled one sets the cursor's visibility and whether the mouse is
	// captured. the game window's context hides it and captures the mouse,
	// and vgui enables its own context only while one of its popups wants
	// the mouse, which none does once hide_stock_menu hides the stock front
	// end. so this pushes a context of its own on top (cursor visible, mouse
	// free) and enables it only while a client screen is open; otherwise
	// it is off and the game's contexts decide as before, so gameplay mouse
	// look is never touched (docs/re/frontend.md).
	class MenuCursor {
	public:
		// true while a client screen takes mouse input; called once a frame.
		using wanted_fn_t = bool ( * )( void* context );

		// true when the running OS has the values it needs.
		static bool supported( ) noexcept;

		~MenuCursor( );

		// listens to frames; the input system is looked up on the game thread
		// the first time a screen wants the cursor. false on an unsupported
		// OS or without a wanted function.
		bool install( Events& events, wanted_fn_t wanted, void* context );

		// stops listening. our context is never popped: the stack's pop takes
		// whatever is on top, which may not be ours, and at shutdown the
		// input system may already be gone. installing again reuses it.
		void remove( );

		// the client's cursor is on right now.
		bool shown( ) const noexcept {
			return m_shown;
		}

		// why it can't show the cursor, or null.
		const char* problem( ) const noexcept {
			return m_problem;
		}

		// its p2sr_status text: shown, the game's, or why it is unavailable.
		void status( char* buffer, std::size_t size ) const noexcept;

	private:
		static void on_frame( void* context, const frame_event_t& event );

		bool connect( ) noexcept;
		void enable( bool enabled ) noexcept;

		Events*                 m_events{ };
		wanted_fn_t             m_wanted{ };
		void*                   m_wanted_context{ };
		sdk::IInputStackSystem* m_input_stack{ };    // the input system's IInputStackSystem
		void*                   m_input_context{ };  // our context on its stack
		const char*             m_problem{ };        // set once connecting failed: stays off
		bool                    m_shown{ };
	};

}

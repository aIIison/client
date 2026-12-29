#pragma once

#include "events.h"

#include <cstddef>
#include <cstdint>

namespace p2sr {

	// what the menu cursor does in a frame.
	enum class menu_cursor_step_t : std::uint8_t {
		keep,     // nothing changed
		show,     // a client screen wants the mouse now
		release,  // none does any more, so the game gets it back
	};

	// wanted: a client screen takes mouse input. shown: the client's cursor is on.
	menu_cursor_step_t menu_cursor_step( bool wanted, bool shown ) noexcept;

	namespace sdk {
		class IBaseClientDLL;
		class IInputStackSystem;
		class IInputSystem;
		class ISurface;
	}

	// menu_cursor: the OS cursor in the client's menus (docs/re/frontend.md). the topmost enabled context of the game's
	// input stack decides about the cursor and the mouse, so this puts one of its own on top, enabled while a client
	// screen is open. on Linux that stack reaches nothing, and the launcher is told instead.
	class MenuCursor {
	public:
		// whether a client screen takes mouse input, asked once a frame.
		using wanted_fn_t = bool ( * )( void* context );

		~MenuCursor( );

		// follows the frames, and finds the input system when a screen first wants the cursor. false
		// without a wanted function.
		bool install( Events& events, wanted_fn_t wanted, void* context );

		// stops listening. our context stays on the stack, as a pop would take whatever is on top, and at
		// shutdown the input system may be gone. installing again uses it again.
		void remove( );

		// whether the client's cursor is on now.
		bool shown( ) const noexcept {
			return m_shown;
		}

		// why it can't show the cursor, or null.
		const char* problem( ) const noexcept {
			return m_problem;
		}

		// its text for p2sr_status.
		void status( char* buffer, std::size_t size ) const noexcept;

	private:
		void on_frame( const frame_event_t& event );

		// puts our context on the stack. false, with the problem set, when it can't, and then this stays off.
		bool connect( ) noexcept;

		// Linux: what tells the launcher, and the game's menus. false, with the problem set, without them.
		bool connect_launcher( ) noexcept;

		// hands the mouse to the client's screens, or back to the game.
		void enable( bool enabled ) noexcept;

		Events*     m_events{ };
		wanted_fn_t m_wanted{ };
		void*       m_wanted_context{ };

		// the game's side. without the client's IN_ClearStates m_client is null.
		sdk::IInputStackSystem* m_input_stack{ };
		sdk::IBaseClientDLL*    m_client{ };
		void*                   m_input_context{ };

		// Linux only, null on Windows.
		sdk::IInputSystem* m_input_system{ };
		sdk::ISurface*     m_surface{ };

		const char* m_problem{ };
		bool        m_shown{ };
	};

}

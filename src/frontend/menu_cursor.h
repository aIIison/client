#pragma once

#include "component.h"
#include "events.h"

#include <cstdint>
#include <string>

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
	class MenuCursor : public SelfAdding< MenuCursor, Component > {
	public:
		MenuCursor( );
		~MenuCursor( ) override;

		// follows the frames, and finds the input system when a screen first wants the cursor.
		void install( ) override;

		// our context stays on the stack, as a pop would take whatever is on top, and at shutdown the input system may be
		// gone. installing again uses it again.
		void remove( ) override;

		std::string status( ) const override;

	private:
		// whether a client screen takes mouse input now.
		bool wanted( ) const;

		void on_frame( const frame_event_t& event );

		// Windows: the window gets the game's cursor back whenever Windows took it away (os::keep_window_cursor).
		void keep_cursor( ) noexcept;

		// puts our context on the stack. false, with the problem set, when it can't, and then this stays off.
		bool connect( ) noexcept;

		// Linux: what tells the launcher, and the game's menus. false, with the problem set, without them.
		bool connect_launcher( ) noexcept;

		// hands the mouse to the client's screens, or back to the game.
		void enable( bool enabled ) noexcept;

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

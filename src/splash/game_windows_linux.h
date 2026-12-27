#pragma once

#include "x11_linux.h"

#include <sys/types.h>

#include <vector>

// the game's windows, as the film sees them. it is told p2sr's process, which becomes the game's launch line with the game
// at its end (docs/re/loader.md). all of that has the system's own process numbers, so the game's windows are the ones
// whose process descends from it.
namespace p2sr::splash {
	class GameWindows {
	public:
		explicit GameWindows( const Display& display );

		// the launch whose windows count from now on.
		void watch( pid_t launch );

		// finds what is there now.
		void look( );

		bool found( ) const noexcept {
			return m_game != 0;
		}

		// something of the launch asks or tells the player something.
		bool asking( ) const noexcept {
			return m_asking;
		}

		// where the inside of the game's window is; empty while there is none, or it is minimised.
		place_t place( ) const;

		// whether the player looks at the game, or at what they started it from while it has no window yet.
		bool in_front( );

		// the film's window: over everything, or right above the game's window and below the others.
		void put_on_top( xid_t film ) const;
		void put_above_game( xid_t film ) const;

		// while the game isn't in front: whether the film, at its place, would hide what the player went to. most desktops
		// draw it over every window, wherever it stands.
		bool in_the_way( const place_t& film ) const;

	private:
		enum class kind_t {
			other,
			game,
			asking,
		};

		struct window_t {
			xid_t  m_window{ };
			kind_t m_kind{ };
		};

		std::vector< xid_t > listed( ) const;
		bool                 on_screen( xid_t window ) const;
		bool                 known( xid_t window ) const;
		kind_t               kind_of( xid_t window ) const;
		bool                 of_type( xid_t window, xid_t type ) const;
		bool                 in_launch( pid_t process ) const;
		xid_t                front( ) const;
		bool                 put_away( ) const;
		bool                 meets( xid_t window, const place_t& film ) const;

		const Display& m_display;
		pid_t          m_launch{ };

		// the windows that were looked at already: what one is never changes.
		std::vector< window_t > m_known;
		bool                    m_looked{ };
		xid_t                   m_game{ };
		bool                    m_asking{ };

		// the window that counts as the game's being in front: its own, or what the player started it from.
		xid_t m_front{ };
		int   m_looks_away{ };
		int   m_looks_to_settle{ };  // what comes to the front within these still counts, after another one closed

		// Xlib's names of what the desktop says about windows.
		xid_t m_client_list{ };
		xid_t m_stacking_list{ };
		xid_t m_active_window{ };
		xid_t m_process_id{ };
		xid_t m_window_type{ };
		xid_t m_dialog_type{ };
		xid_t m_dock_type{ };
		xid_t m_state{ };
		xid_t m_hidden{ };
		xid_t m_workspace{ };
		xid_t m_shown_workspace{ };
	};
}

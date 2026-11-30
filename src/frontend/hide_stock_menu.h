#pragma once

#include "events.h"

#include <atomic>
#include <cstddef>
#include <cstdint>

namespace p2sr {

	// hide_stock_menu: outside a level, the game's own front end is not drawn,
	// so the client's menu is the only one on screen. vgui's GameUI tree holds
	// it under two panels, which are hidden with vgui's own SetVisible:
	// CBaseModPanel (every stock front-end window: the start screen, the main
	// menu with its workshop buttons, the footer) and the GameUI Background
	// Panel. while a map runs they are shown again, so the pause menu works.
	// a load is told apart by the load hooks (load_hooks.h), not by frames,
	// which don't run while the engine loads: at its start the panels are
	// shown, so the stock loading screen works, or kept hidden while the
	// client's own loading screen covers the load (#172). nothing in the
	// game's files changes (docs/re/frontend.md).
	class HideStockMenu {
	public:
		// the panels it hides, by name, and the depth below vgui's root where they sit.
		static constexpr const char* panel_names[]{ "CBaseModPanel", "GameUI Background Panel" };
		static constexpr std::size_t panel_count{ sizeof( panel_names ) / sizeof( panel_names[ 0 ] ) };
		static constexpr int         max_depth{ 2 };

		// true when the running OS has the values it needs.
		static bool supported( ) noexcept;

		~HideStockMenu( );

		// listens to frames; the game's interfaces are looked up on the game
		// thread once the engine is there. false on an unsupported OS.
		bool install( Events& events );
		void remove( );

		// off shows the stock front end again on the next frame.
		void set_enabled( bool enabled ) noexcept {
			m_enabled.store( enabled, std::memory_order_relaxed );
		}

		// whether it is hiding the stock front end right now.
		bool hiding( ) const noexcept {
			return m_hiding;
		}

		// a load started (from the load hooks, on the game thread, with no
		// frame until it ends). client_screen: the client's loading screen
		// covers it, so the stock front end, its loading screen included,
		// stays hidden until release_load( ), row on or off. otherwise the
		// stock front end is shown now, so its loading screen draws.
		void load_started( bool client_screen ) noexcept;

		// the client's loading screen closed: frames decide again.
		void release_load( ) noexcept {
			m_load_hidden = false;
		}

	private:
		using vpanel_t = std::uintptr_t;

		static void on_frame( void* context, const frame_event_t& event );

		bool connect( ) noexcept;
		bool find_panels( ) noexcept;
		bool ready( bool search_now ) noexcept;
		void show( bool visible ) noexcept;

		Events*          m_events{ };
		void*            m_panel{ };        // vgui2's IPanel
		void*            m_engine_vgui{ };  // the engine's IEngineVGui
		vpanel_t         m_panels[ panel_count ]{ };
		bool             m_connected{ };
		bool             m_unavailable{ };  // an interface is missing: stays off
		std::atomic_bool m_enabled{ true };
		bool             m_hiding{ };
		bool             m_load_hidden{ };  // the client's loading screen is up
		std::uint32_t    m_frames{ };
	};

}

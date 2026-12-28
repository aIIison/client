#pragma once

#include "engine/engine_vgui.h"
#include "events.h"
#include "vgui/panel.h"

#include <atomic>
#include <cstddef>
#include <cstdint>

namespace p2sr {

	class PauseTakeover;

	// hide_stock_menu: outside a level, and behind the client's pause menu, the game's own front end isn't drawn
	// (docs/re/frontend.md). two of vgui's panels are hidden with SetVisible: CBaseModPanel, with every stock window and
	// the game's logo, and the GameUI Background Panel. a load is told by the load hooks, as no frame runs then.
	class HideStockMenu {
	public:
		// the panels it hides, and how deep below vgui's root they sit at most.
		static constexpr const char* panel_names[]{ "CBaseModPanel", "GameUI Background Panel" };
		static constexpr std::size_t panel_count{ sizeof( panel_names ) / sizeof( panel_names[ 0 ] ) };
		static constexpr int         max_depth{ 2 };

		~HideStockMenu( );

		// follows the frames and the pause, and finds the game's interfaces once they are needed.
		bool install( Events& events, const PauseTakeover& pause );
		void remove( );

		// off, the stock front end shows again from the next frame on.
		void set_enabled( bool enabled ) noexcept {
			m_enabled.store( enabled, std::memory_order_relaxed );
		}

		// whether it is hiding the stock front end right now.
		bool hiding( ) const noexcept {
			return m_hiding;
		}

		// a load started, on the game thread. with the client's loading screen over it the panels stay as
		// they are until release_load( ), whatever the row says. else they are shown now, so the stock
		// loading screen draws.
		void load_started( bool client_screen ) noexcept;

		// the client's loading screen closed, so the frames decide again.
		void release_load( ) noexcept {
			m_load_kept = false;
		}

	private:
		void on_frame( const frame_event_t& event );

		// whether nothing of the stock front end is needed: at the menu, or paused with the client's own screen.
		bool unneeded( const game_state_t& state ) const noexcept;

		// finds the game's interfaces. false when one is missing.
		bool connect( ) noexcept;

		// finds the panels by name. false while one doesn't exist yet.
		bool find_panels( ) noexcept;

		void show( bool visible ) noexcept;

		Events*              m_events{ };
		const PauseTakeover* m_pause{ };
		sdk::IPanel*         m_panel{ };
		sdk::IEngineVGui*    m_engine_vgui{ };
		sdk::VPANEL          m_panels[ panel_count ]{ };
		bool                 m_connected{ };
		bool                 m_unavailable{ };  // an interface is missing: stays off
		std::atomic_bool     m_enabled{ true };
		bool                 m_hiding{ };
		bool                 m_load_kept{ };  // the client's loading screen covers a load
		std::uint32_t        m_frames{ };
	};

}

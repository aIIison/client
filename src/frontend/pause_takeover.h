#pragma once

#include "client/base_mod_panel.h"
#include "component.h"
#include "engine/engine_vgui.h"
#include "events.h"
#include "hook.h"
#include "typed_hook.h"

#include <cstdint>

namespace p2sr {

	// pause_takeover: the client's pause menu opens in place of the stock one (docs/re/frontend.md). Esc runs the
	// engine's gameui_activate, which pauses the game and last has CBaseModPanel open the stock menu: a detour of that
	// step asks the client's menu first. when it doesn't open, the stock one does. game thread only.
	class PauseTakeover : public SelfAdding< PauseTakeover, Component > {
	public:
		PauseTakeover( );
		~PauseTakeover( ) override;

		// waits for the client module, then hooks it once.
		void install( ) override;
		void remove( ) override;

		void report( Report& report ) const override;

		// whether the detour is in, and on Linux the delayed activation's call too.
		bool hooked( ) const noexcept {
			return m_OnGameUIActivated.installed( );
		}

		// Esc's last step, from the detour or from RunFrame's delayed call on Linux: opens the client's
		// menu, or lets the original open the stock one.
		static void OnGameUIActivated( sdk::CBaseModPanel* panel );

		// whether the game's UI is up, so the game is paused for it. false before the engine is there.
		bool game_ui_visible( ) const noexcept;

		// whether it is up without a stock menu in it, as the client has the screen.
		bool stock_menu_closed( ) const noexcept {
			return m_stock_menu_closed && game_ui_visible( );
		}

		// whether a panel of the client's or its console has the pause, so that no menu opens over it.
		bool screen_holds_pause( ) const;

	private:
		static PauseTakeover* m_instance;

		static inline Hook< void( sdk::CBaseModPanel* panel ) > m_OnGameUIActivated;

		void on_frame( const frame_event_t& event );

		// whether the client has the screen: a panel of its own already, or its pause menu, which this opens.
		bool keeps_stock_menu_closed( );
		bool open_menu( );

		// hooks the function, and on Linux the delayed call too. false, having told why, when it can't.
		bool hook( );
		bool hook_delayed( );
		void hook_failed( const char* why );

		CallSitePatch     m_delayed;  // Linux: RunFrame's direct call of the body
		sdk::IEngineVGui* m_engine_vgui{ };
		std::uint32_t     m_frames{ };
		bool              m_stock_menu_closed{ };  // the last time the game's UI came up
	};

}

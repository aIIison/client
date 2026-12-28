#pragma once

#include "client/base_mod_panel.h"
#include "engine/engine_vgui.h"
#include "events.h"
#include "hook.h"
#include "typed_hook.h"

#include <atomic>
#include <cstdint>

namespace p2sr {

	// pause_takeover: the client's pause menu opens in place of the stock one (docs/re/frontend.md). Esc runs the
	// engine's gameui_activate, which pauses the game and last has CBaseModPanel open the stock menu: a detour of that
	// step asks the client's menu first. when it doesn't open, the stock one does. game thread only.
	class PauseTakeover {
	public:
		// opens the client's pause menu. true when it did, so the stock one doesn't.
		using open_fn_t = bool ( * )( void* context );

		// why the detour couldn't go in, as one sentence.
		using failed_fn_t = void ( * )( void* context, const char* why );

		// whether a client screen paused the game through the GameUI itself, as the run-finished panel
		// does. then no menu opens over it, neither the client's nor the stock one.
		using keep_closed_fn_t = bool ( * )( void* context );

		struct sources_t {
			Events*          m_events;
			open_fn_t        m_open;
			failed_fn_t      m_failed;       // may be null
			keep_closed_fn_t m_keep_closed;  // may be null
			void*            m_context;
		};

		PauseTakeover( ) = default;
		~PauseTakeover( );
		PauseTakeover( const PauseTakeover& )            = delete;
		PauseTakeover& operator=( const PauseTakeover& ) = delete;

		// waits for the client module, then hooks it once.
		bool install( const sources_t& sources );
		void remove( );

		// off, the stock pause menu opens again, from the next Esc on.
		void set_enabled( bool enabled ) noexcept {
			m_enabled.store( enabled, std::memory_order_relaxed );
		}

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

	private:
		static PauseTakeover* m_instance;

		static inline Hook< void( sdk::CBaseModPanel* panel ) > m_OnGameUIActivated;

		void on_frame( const frame_event_t& event );

		// whether the client has the screen: a panel of its own already, or its pause menu, which this opens.
		bool keeps_stock_menu_closed( );

		// hooks the function, and on Linux the delayed call too. false, having told m_failed why, when it can't.
		bool hook( );
		bool hook_delayed( );
		void fail( const char* why );

		sources_t         m_sources{ };
		CallSitePatch     m_delayed;  // Linux: RunFrame's direct call of the body
		sdk::IEngineVGui* m_engine_vgui{ };
		std::uint32_t     m_frames{ };
		std::atomic_bool  m_enabled{ true };
		bool              m_stock_menu_closed{ };  // the last time the game's UI came up
	};

}

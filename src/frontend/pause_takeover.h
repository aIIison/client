#pragma once

#include "abi.h"
#include "address.h"
#include "detour.h"
#include "events.h"
#include "hook.h"
#include "interfaces/engine.h"

#include <atomic>
#include <cstdint>

namespace p2sr {

	// pause_takeover: Esc (or the controller's start button) in a level runs
	// the engine's gameui_activate. That pauses the game the stock way
	// (CGameUI::OnGameUIActivated sends setpause nomsg) and, as its last
	// step, has CBaseModPanel open the stock in-game menu. A detour on that
	// last step hands the request to the client's pause menu instead, so the
	// pause itself stays the game's own, challenge mode included. When the
	// client's menu doesn't open (the row is off, no map runs, the UI can't
	// draw), the stock menu opens as before. Resume is the engine's
	// gameui_hide, which unpauses the way the stock Resume and a second Esc
	// do. Everything on the game thread (docs/re/frontend.md).
	class PauseTakeover {
	public:
		// the client's pause menu: true when it opened, so the stock one doesn't.
		using open_fn_t = bool ( * )( void* context );

		// the detour couldn't install on this game; why, as one sentence.
		using failed_fn_t = void ( * )( void* context, const char* why );

		// a client screen paused the game through the GameUI itself, as the
		// stock scoreboard does (the run-finished panel, #350): no menu
		// opens over it, neither the client's nor the stock one.
		using keep_closed_fn_t = bool ( * )( void* context );

		struct sources_t {
			Events*          m_events;
			open_fn_t        m_open;
			failed_fn_t      m_failed;       // may be null
			keep_closed_fn_t m_keep_closed;  // may be null
			void*            m_context;
		};

		// how many frames apart the client module is looked for until it's loaded.
		static constexpr std::uint32_t find_interval_frames{ 60 };

		// true when the running OS has the signature it needs.
		static bool supported( ) noexcept;

		PauseTakeover( ) = default;
		~PauseTakeover( );
		PauseTakeover( const PauseTakeover& )            = delete;
		PauseTakeover& operator=( const PauseTakeover& ) = delete;

		// listens to frames until the client module is there, then hooks it
		// once and stops listening. false on an unsupported OS.
		bool install( const sources_t& sources );
		void remove( );

		// off: the stock pause menu opens again from the next Esc on.
		void set_enabled( bool enabled ) noexcept {
			m_enabled.store( enabled, std::memory_order_relaxed );
		}

		// the detour is in place (and, on Linux, the delayed activation's call).
		bool hooked( ) const noexcept {
			return m_detour.installed( );
		}

		// an activation, from the detour or from RunFrame's delayed call on
		// Linux: the client's menu, or the stock one through the original.
		static void activate( void* self );

		// IEngineVGui::IsGameUIVisible: the game's UI is up, so the game is
		// paused for it. false before the engine is there.
		bool game_ui_visible( ) const noexcept;

	private:
		using activated_fn_t = void( P2SR_THISCALL* )( void* self );

		static PauseTakeover*                m_instance;
		static std::atomic< activated_fn_t > m_original;
		static void P2SR_THISCALL_HOOK       OnGameUIActivated( void* self P2SR_EDX );
		static void                          on_frame( void* context, const frame_event_t& event );

		// hooks the client module; false (and m_failed told why) when it can't.
		bool hook( );
		bool hook_delayed( const Address& activated );
		void fail( const char* why );

		sources_t         m_sources{ };
		Detour            m_detour;
		CallSitePatch     m_delayed;  // Linux: RunFrame's direct call of the body
		sdk::IEngineVGui* m_engine_vgui{ };
		std::uint32_t     m_frames{ };
		std::atomic_bool  m_enabled{ true };
	};

}

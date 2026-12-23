#pragma once

#include "abi.h"
#include "events.h"
#include "hook.h"
#include "interfaces/engine.h"

#include <atomic>
#include <cstdint>

namespace p2sr {

	// console_takeover: the client's console opens in place of the game's (docs/re/console.md). ShowConsole
	// and the panel's own Activate, which -console uses, are hooked. it pauses a level as the stock one
	// does, and while it holds that pause it counts as the visible console, so toggleconsole closes it with
	// the stock HideConsole( ) and HideGameUI( ). what it doesn't take goes on as in the stock game. game
	// thread only.
	class ConsoleTakeover {
	public:
		// the client's console should open. true when it did, so the stock one doesn't.
		using open_fn_t = bool ( * )( void* context );

		// why the hooks couldn't go in, as one sentence.
		using failed_fn_t = void ( * )( void* context, const char* why );

		// whether the client's console is open and holds a pause it made.
		using holding_fn_t = bool ( * )( void* context );

		// toggleconsole closes the client's console. the command itself ends the pause right after.
		using hide_fn_t = void ( * )( void* context );

		struct sources_t {
			Events*     m_events;
			open_fn_t   m_open;
			failed_fn_t m_failed = nullptr;  // may be null

			// without both, toggleconsole doesn't close the client's console.
			holding_fn_t m_holding = nullptr;
			hide_fn_t    m_hide    = nullptr;

			void* m_context = nullptr;
		};

		// whether this OS has the slots it needs.
		static bool supported( ) noexcept;

		ConsoleTakeover( ) = default;
		~ConsoleTakeover( );
		ConsoleTakeover( const ConsoleTakeover& )            = delete;
		ConsoleTakeover& operator=( const ConsoleTakeover& ) = delete;

		// waits for the client module, then hooks it once. false on an unsupported OS.
		bool install( const sources_t& sources );
		void remove( );

		// off, the stock console opens again, from the next request on.
		void set_enabled( bool enabled ) noexcept {
			m_enabled.store( enabled, std::memory_order_relaxed );
		}

		bool hooked( ) const noexcept {
			return m_show_console.installed( ) && m_activate.installed( );
		}

		// ends pause_game( )'s pause as the stock console does when it closes: HideGameUI( ), which queues
		// unpause. false when the slot isn't known.
		bool resume_game( );

		// pauses a level as the stock console does before it shows its panel: ActivateGameUI( ), where the
		// game's UI sends setpause nomsg. true when the GameUI is up afterwards. only for use in a level.
		bool pause_game( );

		// true during that call, so the pause menu knows it isn't meant.
		bool activating( ) const noexcept {
			return m_activating;
		}

	private:
		using method_fn_t = void( P2SR_THISCALL* )( void* self );
		using query_fn_t  = bool( P2SR_THISCALL* )( void* self );

		static ConsoleTakeover*           m_instance;
		static std::atomic< method_fn_t > m_original_show_console;
		static std::atomic< method_fn_t > m_original_activate;
		static std::atomic< method_fn_t > m_original_hide_console;
		static std::atomic< query_fn_t >  m_original_is_console_visible;

		static void P2SR_THISCALL_HOOK ShowConsole( void* self P2SR_EDX );
		static void P2SR_THISCALL_HOOK Activate( void* self P2SR_EDX );
		static void P2SR_THISCALL_HOOK HideConsole( void* self P2SR_EDX );
		static bool P2SR_THISCALL_HOOK IsConsoleVisible( void* self P2SR_EDX );

		void on_frame( const frame_event_t& event );

		// offers the client's console a request. true when it takes it.
		bool take( ) const;

		// whether the client's console holds a pause toggleconsole should end.
		bool holding( ) const;

		// hooks what toggleconsole closes with. false, hooking nothing, when the slots aren't known.
		bool hook_close( sdk::IEngineVGui* engine_vgui );

		// hooks what opens the console. false, having told m_failed why, when it can't.
		bool hook( );
		void fail( const char* why );

		sources_t         m_sources{ };
		sdk::IEngineVGui* m_engine_vgui{ };
		bool              m_activating{ };
		VmtHook           m_show_console;
		VmtHook           m_activate;
		VmtHook           m_hide_console;
		VmtHook           m_is_console_visible;
		std::uint32_t     m_frames{ };
		std::atomic_bool  m_enabled{ true };
	};

}

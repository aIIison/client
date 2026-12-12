#pragma once

#include "abi.h"
#include "events.h"
#include "hook.h"
#include "interfaces/engine.h"

#include <atomic>
#include <cstdint>

namespace p2sr {

	// console_takeover: the stock console panel never shows; the client's
	// console opens in its place (#276, docs/re/console.md). showconsole and
	// toggleconsole (what the console key is bound to) run the engine's
	// IEngineVGui::ShowConsole, which activates the GameUI (pausing a level)
	// and then the panel; a hook on that slot hands the request to the
	// client's console instead. The client's console pauses a level as the
	// stock one does (#1016): opening it calls pause_game( ), the same
	// ActivateGameUI the stock ShowConsole calls first, from inside the hook
	// when the console key's bind got there. A hook on the panel's own
	// IGameConsole::Activate catches the other path to it, the engine's
	// start-up -console (which doesn't pause in the stock game either), and a
	// panel already up when the hooks go in is hidden. When the client's
	// console doesn't take a request (its row is off, the UI can't draw), the
	// stock path runs unchanged. While the client's console holds a pause it
	// made, IsConsoleVisible( ) answers true and HideConsole( ) closes it
	// (#1062): toggleconsole then closes it exactly as it closes the stock
	// panel, HideConsole( ) and HideGameUI( ) inside the command, and the
	// console's own close (its key, Esc) runs HideGameUI( ) at once, as the
	// stock panel's does. Everything on the game thread.
	class ConsoleTakeover {
	public:
		// the client's console was asked to show: true when it took the
		// request, so the stock panel doesn't open.
		using open_fn_t = bool ( * )( void* context );

		// the hooks couldn't install on this game; why, as one sentence.
		using failed_fn_t = void ( * )( void* context, const char* why );

		// the client's console is open and holds a pause it made.
		using holding_fn_t = bool ( * )( void* context );

		// toggleconsole closes the client's console; the command itself
		// ends the pause right after (HideGameUI).
		using hide_fn_t = void ( * )( void* context );

		struct sources_t {
			Events*      m_events;
			open_fn_t    m_open;
			failed_fn_t  m_failed  = nullptr;  // may be null
			holding_fn_t m_holding = nullptr;  // may be null: toggleconsole doesn't close the client's console
			hide_fn_t    m_hide    = nullptr;  // may be null, as m_holding
			void*        m_context = nullptr;
		};

		// how many frames apart the client module is looked for until it's loaded.
		static constexpr std::uint32_t find_interval_frames{ 60 };

		// true when the running OS has the slots it needs.
		static bool supported( ) noexcept;

		ConsoleTakeover( ) = default;
		~ConsoleTakeover( );
		ConsoleTakeover( const ConsoleTakeover& )            = delete;
		ConsoleTakeover& operator=( const ConsoleTakeover& ) = delete;

		// listens to frames until the client module is there, then hooks it
		// once and stops listening. false on an unsupported OS.
		bool install( const sources_t& sources );
		void remove( );

		// off: the stock console opens again from the next request on.
		void set_enabled( bool enabled ) noexcept {
			m_enabled.store( enabled, std::memory_order_relaxed );
		}

		bool hooked( ) const noexcept {
			return m_show_console.installed( ) && m_activate.installed( );
		}

		// ends a pause pause_game( ) made the way the stock console's close
		// does: HideGameUI( ) now, which queues unpause and hides the GameUI.
		// false when the slot isn't known.
		bool resume_game( );

		// activates the GameUI exactly as the stock ShowConsole does before
		// it shows its panel: the game's UI sends setpause nomsg, so a level
		// pauses the stock console's way. activating( ) is true during the
		// call, so the pause menu keeps closed: the console is what is up.
		// true when the GameUI is up after it. call it only in a level.
		bool pause_game( );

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
		static void                    on_frame( void* context, const frame_event_t& event );

		// the client's console takes the request.
		bool take( ) const;
		// the client's console holds a pause toggleconsole should end.
		bool holding( ) const;
		// hooks toggleconsole's close; false (and nothing hooked) when the
		// slots aren't known.
		bool hook_close( sdk::IEngineVGui* engine_vgui );

		// hooks both slots; false (and m_failed told why) when it can't.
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

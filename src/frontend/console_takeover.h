#pragma once

#include "client/game_console.h"
#include "engine/engine_vgui.h"
#include "events.h"
#include "typed_hook.h"

#include <atomic>
#include <cstdint>

namespace p2sr {

	// console_takeover: the client's console opens in place of the game's (docs/re/console.md), through hooks on
	// ShowConsole and the panel's own Activate. it pauses a level as the stock one does, and counts as the visible
	// console meanwhile, so toggleconsole closes it. what it doesn't take goes on as before. game thread only.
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

		ConsoleTakeover( ) = default;
		~ConsoleTakeover( );
		ConsoleTakeover( const ConsoleTakeover& )            = delete;
		ConsoleTakeover& operator=( const ConsoleTakeover& ) = delete;

		// waits for the client module, then hooks it once.
		bool install( const sources_t& sources );
		void remove( );

		// off, the stock console opens again, from the next request on.
		void set_enabled( bool enabled ) noexcept {
			m_enabled.store( enabled, std::memory_order_relaxed );
		}

		bool hooked( ) const noexcept {
			return m_ShowConsole.installed( ) && m_Activate.installed( );
		}

		// ends pause_game( )'s pause as the stock console does when it closes: HideGameUI( ), which queues
		// unpause. false while nothing is hooked.
		bool resume_game( );

		// pauses a level as the stock console does before it shows its panel: ActivateGameUI( ), where the
		// game's UI sends setpause nomsg. true when the GameUI is up afterwards. only for use in a level.
		bool pause_game( );

		// true during that call, so the pause menu knows it isn't meant.
		bool activating( ) const noexcept {
			return m_activating;
		}

	private:
		static ConsoleTakeover* m_instance;

		static void ShowConsole( sdk::IEngineVGui* engine_vgui );
		static void Activate( sdk::IGameConsole* panel );
		static void HideConsole( sdk::IEngineVGui* engine_vgui );
		static bool IsConsoleVisible( sdk::IEngineVGui* engine_vgui );

		static inline Hook< void( sdk::IEngineVGui* engine_vgui ) > m_ShowConsole;
		static inline Hook< void( sdk::IGameConsole* panel ) >      m_Activate;
		static inline Hook< void( sdk::IEngineVGui* engine_vgui ) > m_HideConsole;
		static inline Hook< bool( sdk::IEngineVGui* engine_vgui ) > m_IsConsoleVisible;

		void on_frame( const frame_event_t& event );

		// offers the client's console a request. true when it takes it.
		bool take( ) const;

		// whether the client's console holds a pause toggleconsole should end.
		bool holding( ) const;

		// hooks what toggleconsole closes with. false, hooking nothing, when it can't.
		bool hook_close( sdk::IEngineVGui* engine_vgui );

		// hooks what opens the console. false, having told m_failed why, when it can't.
		bool hook( );
		void fail( const char* why );

		sources_t         m_sources{ };
		sdk::IEngineVGui* m_engine_vgui{ };
		bool              m_activating{ };
		std::uint32_t     m_frames{ };
		std::atomic_bool  m_enabled{ true };
	};

}

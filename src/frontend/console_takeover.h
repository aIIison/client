#pragma once

#include "client/game_console.h"
#include "component.h"
#include "engine/engine_vgui.h"
#include "events.h"
#include "typed_hook.h"

#include <cstdint>

namespace p2sr {

	// console_takeover: the client's console opens in place of the game's (docs/re/console.md), through hooks on
	// ShowConsole and the panel's own Activate. it pauses a level as the stock one does, and counts as the visible
	// console meanwhile, so toggleconsole closes it. what it doesn't take goes on as before. game thread only.
	class ConsoleTakeover : public SelfAdding< ConsoleTakeover, Component > {
	public:
		ConsoleTakeover( );
		~ConsoleTakeover( ) override;

		// waits for the client module, then hooks it once.
		void install( ) override;
		void remove( ) override;
		void report( Report& report ) const override;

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

		// hooks what opens the console. false, having told why, when it can't.
		bool hook( );
		void hook_failed( const char* why );

		sdk::IEngineVGui* m_engine_vgui{ };
		bool              m_activating{ };
		std::uint32_t     m_frames{ };
	};

}

#pragma once

#include "interface.h"
#include "vgui/panel.h"
#include "virtual.h"

namespace p2sr::sdk {

	// VEngineVGui001: the GameUI (the stock menus), the console and the loading screen (docs/re/frontend.md).
	class IEngineVGui final : public Interface {
	public:
		static constexpr const char* version{ "VEngineVGui001" };

		// the public SDK's VGuiPanel_t: the panel every other one is below.
		static constexpr int PANEL_ROOT{ 0 };

		using VirtualDtor::Virtual;

		union {
			Virtual< VPANEL( int type ), 1 > GetPanel;

			// the GameUI is up, with the game paused for it, until gameui_hide or Esc hides it again.
			Virtual< bool( ), 2 > IsGameUIVisible;

			// shows the GameUI and has the game's UI pause a level (setpause nomsg), then open its menu. it is the
			// first thing ShowConsole does (docs/re/console.md).
			Virtual< void( ), 3 > ActivateGameUI;

			// what gameui_hide runs: in a paused level it queues unpause, then hides the GameUI. toggleconsole calls
			// it right after HideConsole when it closes the console.
			Virtual< void( ), 15 > HideGameUI;

			// activates the GameUI, which pauses a level, and then the console panel. showconsole and toggleconsole
			// run it.
			Virtual< void( ), 16 > ShowConsole;

			// toggleconsole asks IsConsoleVisible first; when it is true, it runs HideConsole and HideGameUI.
			Virtual< void( ), 17 > HideConsole;
			Virtual< bool( ), 18 > IsConsoleVisible;

			// the loading screen, on the main thread for every load: from the start of the loading plaque, from its
			// end, and as the load moves on.
			Virtual< void( const char* level, bool local_server ), 21 > OnLevelLoadingStarted;
			Virtual< void( ), 22 >                                      OnLevelLoadingFinished;
			Virtual< void( int stage ), 26 >                            UpdateProgressBar;
		};
	};
	static_assert( sizeof( IEngineVGui ) == 1, "nothing may stand before a Virtual" );

}

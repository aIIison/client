#pragma once

#include "component.h"
#include "held_pause.h"

// the game behind the client's screens: pausing it and going on, leaving the map, quitting, and what holds it paused.
namespace p2sr::menu {
	class GameMenu : public SelfAdding< GameMenu, Component > {
	public:
		GameMenu( );

		bool resume_game( );  // gameui_hide, the stock Resume
		bool pause_game( );   // false when the stock pause menu would open over the client's
		bool leave_map( );
		bool quit_game( );

		// the pause menu and Settings go, for an editor that shows over the running game.
		void close_menus( );

		// how a panel at a run's end pauses the game under it.
		void pause_behind( pause_actions_t& actions ) const;

		// the pause menu, or the game's own menu, is up.
		bool over_pause( ) const;

		// a finished attempt's panel, or the pre-run check, holds the game paused.
		bool panel_holds_pause( ) const;

		// what holds the game paused, in words; null when it is nothing the client knows of.
		const char* pause_cause( ) const;

		// whether a screen has the keys: one of the client's, or the game's own menu.
		bool screen_up( ) const noexcept;
	};
}

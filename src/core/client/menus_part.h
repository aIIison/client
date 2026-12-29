#pragma once

#include "client.h"
#include "leaderboard.h"
#include "menus/held_pause.h"

namespace p2sr {

	// what every menu asks of the game. each screen is a class of its own that adds itself (menus/screen.h).
	struct MenusPart {
		explicit MenusPart( Client* client ) : m_client( client ) {
		}

		bool resume_game( );  // gameui_hide, the stock Resume
		bool pause_game( );   // false when the stock pause menu would open over the client's
		bool leave_map( );

		// the pause menu and Settings go, for an editor that shows over the running game.
		void close_menus( );

		bool quit_game( );

		// by its name, from the main menu. false when it can't open.
		bool open_screen( const char* screen );

		// every screen's Play starts in Run mode, whatever the mode was. Practice switches to practice mode, and
		// Continue keeps the mode.
		void play_in_run_mode( );
		bool in_run_mode( ) const;

		// passes on whether a new run's start worked; the run that was going ends then.
		bool end_run_after( bool started );

		// an online coop session, not both players on this screen; and whether this player hosts it.
		bool online_coop( ) const;
		bool online_host( ) const;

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

		Client* m_client{ };

		// the leaderboard client and its worker, for the boards, submitting runs and the update check.
		Leaderboard m_leaderboard;
	};

	// a callback that calls the menus: menus_callback< &MenusPart::leave_map >.
	template < auto... path >
	inline constexpr auto menus_callback = member_callback< &Client::menus, path... >;

}

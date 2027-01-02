#include "console.h"

#include "client.h"
#include "console_takeover.h"
#include "game_state.h"
#include "menus/game_menu.h"
#include "menus/pause_screen.h"
#include "pause_takeover.h"

// the level under the console: its pause, and who gets the console's key there.
namespace p2sr::console {
	// it pauses a level as the stock console does, with no menu over it.
	bool Console::pause_level( ) {
		const game_state_t& state = client( ).game_state( );

		// is a map running?
		if( !state.m_map[ 0 ] || state.m_loading )
			return false;

		// is it paused already?
		if( get< PauseTakeover >( ).game_ui_visible( ) )
			return false;

		return get< ConsoleTakeover >( ).pause_game( );
	}

	void Console::resume_level( ) {
		// is the game still paused, and by the console alone?
		const bool paused   = get< PauseTakeover >( ).game_ui_visible( );
		const bool by_other = get< pause::PauseScreen >( ).showing( ) || get< menu::GameMenu >( ).panel_holds_pause( );

		if( !paused || by_other )
			return;

		// at once, as the stock panel's own close; else with a command, which waits its turn.
		if( !get< ConsoleTakeover >( ).resume_game( ) )
			get< menu::GameMenu >( ).resume_game( );
	}

	// in a running level with no screen up, the key's own bind opens the console through the takeover.
	bool Console::key_to_game( ) const {
		const game_state_t& state = client( ).game_state( );

		// is a map running?
		if( !state.m_map[ 0 ] || state.m_loading )
			return false;

		// would the bind open the client's console?
		if( !get< ConsoleTakeover >( ).hooked( ) )
			return false;

		return !get< menu::GameMenu >( ).screen_up( );
	}
}

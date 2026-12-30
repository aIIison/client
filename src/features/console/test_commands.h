#pragma once

#include "component.h"

// the console commands of the game tests and of development, which play the game and its screens without a player.
namespace p2sr::console {
	class TestCommands : public SelfAdding< TestCommands, Component > {
	public:
		TestCommands( );

		void first_frame( ) override;

		// what p2sr_ui_probe may do on a screen: the action asked for in a game test, else none.
		static const char* probe_action( const char* asked, bool test_mode ) noexcept;
	};
}

#pragma once

#include "component.h"

#include <cstddef>
#include <string>

// p2sr_options, by which the game tests read and change the game options' pages without a player.
namespace p2sr::game_options {
	class GameOptionsScreen;

	// how many of the pages' values differ from what the game holds now; 0 when everything matches.
	std::size_t mismatches( GameOptionsScreen& screen );

	// what p2sr_options says after it did a line of count words, the command's own name included.
	std::string options_answer( GameOptionsScreen& screen, int count, const char* const* arguments );

	class GameOptionsCommands : public SelfAdding< GameOptionsCommands, Component > {
	public:
		GameOptionsCommands( );

		void first_frame( ) override;
	};
}

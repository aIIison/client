#pragma once

#include "component.h"

// the game tests' command that plays the category chosen on the Full game screen.
namespace p2sr::fullgame {
	class FullgameCommands : public SelfAdding< FullgameCommands, Component > {
	public:
		FullgameCommands( );

		void first_frame( ) override;
	};
}

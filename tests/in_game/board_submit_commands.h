#pragma once

#include "component.h"

// what the game test of submitting runs presses (tests/game/board_submit.cfg).
namespace p2sr {
	class BoardSubmitCommands : public SelfAdding< BoardSubmitCommands, Component > {
	public:
		BoardSubmitCommands( );

		void first_frame( ) override;
	};
}

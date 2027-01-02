#pragma once

#include "component.h"

// the game tests' command that reads the challenge mode browser's Board tab.
namespace p2sr::cm {
	class ChallengeModeCommands : public SelfAdding< ChallengeModeCommands, Component > {
	public:
		ChallengeModeCommands( );

		void first_frame( ) override;
	};
}

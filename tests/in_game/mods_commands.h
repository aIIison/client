#pragma once

#include "component.h"

// what the game test of the modpacks opens (tests/game/modpacks.cfg).
namespace p2sr {
	class ModsCommands : public SelfAdding< ModsCommands, Component > {
	public:
		ModsCommands( );

		void first_frame( ) override;
	};
}

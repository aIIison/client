#pragma once

#include "component.h"

// the game tests' command for a restart of the game.
namespace p2sr {
	class LoadingCommands : public SelfAdding< LoadingCommands, Component > {
	public:
		LoadingCommands( );

		void first_frame( ) override;
	};
}

#pragma once

#include "component.h"

// the game tests' command for the point a takeover is at.
namespace p2sr {
	class TakeoverCommands : public SelfAdding< TakeoverCommands, Component > {
	public:
		TakeoverCommands( );

		void first_frame( ) override;
	};
}

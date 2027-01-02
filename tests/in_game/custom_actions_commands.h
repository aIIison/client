#pragma once

#include "component.h"

// the game tests' command that makes a custom action, which a player does on Keys & mouse.
namespace p2sr::custom_actions {
	class CustomActionsCommands : public SelfAdding< CustomActionsCommands, Component > {
	public:
		CustomActionsCommands( );

		void first_frame( ) override;
	};
}

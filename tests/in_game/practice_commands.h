#pragma once

#include "component.h"

// the game tests' command for practice savestates.
namespace p2sr {
	class PracticeCommands : public SelfAdding< PracticeCommands, Component > {
	public:
		PracticeCommands( );

		void first_frame( ) override;
	};
}

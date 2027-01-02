#pragma once

#include "component.h"

// the game tests' command that says how the mouse is set for a viewsnap, and where given counts would turn the view.
namespace p2sr::viewsnaps {
	class ViewsnapCommands : public SelfAdding< ViewsnapCommands, Component > {
	public:
		ViewsnapCommands( );

		void first_frame( ) override;
	};
}

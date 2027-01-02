#pragma once

#include "component.h"

// the Workshop page's console commands for a scripted game test.
namespace p2sr::workshop {
	class WorkshopCommands : public SelfAdding< WorkshopCommands, Component > {
	public:
		WorkshopCommands( );

		void first_frame( ) override;
	};
}

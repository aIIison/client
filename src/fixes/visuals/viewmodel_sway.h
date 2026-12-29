#pragma once

#include "address.h"
#include "feature.h"
#include "hook.h"

#include <cstdint>
#include <vector>

namespace p2sr {

	// no_weapon_sway: the portal gun doesn't lag behind the view as the player turns. the view model moves itself back
	// along the last facing in CalcViewModelLag, each frame; while the row is on, that function returns at once. off,
	// the game's bytes are back. only this client's view changes. game thread only.
	class ViewmodelSway : public Feature< ViewmodelSway > {
	public:
		ViewmodelSway( );
		~ViewmodelSway( ) override;

		// finds the function, but patches nothing until it is on.
		void install( ) override;
		void remove( ) override;

		// on writes a return over the function's start, off puts the game's bytes back.
		void set_enabled( bool on ) override;

	private:
		Address                     m_function;
		std::vector< std::uint8_t > m_original;
		std::vector< std::uint8_t > m_return;
		BytePatch                   m_patch;
	};

}

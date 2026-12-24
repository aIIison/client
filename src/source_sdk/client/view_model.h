#pragma once

#include "function.h"
#include "game_modules.h"
#include "game_state.h"

namespace p2sr::sdk {

	// the weapon in the player's view.
	class C_BaseViewModel {
	public:
		// moves it behind the view as that turns (docs/re/viewmodel.md).
		static inline Function< void( C_BaseViewModel* view_model, vector_t* origin, vector_t* angles,
		                              vector_t* original_angles ) >
		    CalcViewModelLag{ client,
		                      "53 8B DC 83 EC 08 83 E4 F0 83 C4 04 55 8B 6B 04 89 6C 24 04 8B EC 83 EC 1C 56 6A 00",
		                      "56 53 83 EC 24 8B 74 24 30 8B 5C 24 34 6A" };
	};

}

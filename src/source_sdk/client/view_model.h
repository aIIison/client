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
		    CalcViewModelLag{
		        client,
		        "53 8B DC 83 EC 08 83 E4 F0 83 C4 04 55 8B 6B 04 89 6C 24 04 8B EC 83 EC 1C 56 6A 00 6A 00 8D 45 F4 8B "
		        "F1 8B 4B 0C 50 51 E8 ? ? ? ? 8B 15 ? ? ? ? F3 0F 10 42 10 83 C4 10 0F 2E 05 ? ? ? ? 9F F6 C4 44 0F 8B "
		        "? ? ? ? F3 0F 10 6D F8 F3 0F 10 75 FC F3 0F 5C AE BC 0D 00 00",
		        on_linux( "56 53 83 EC 24 8B 74 24 30 8B 5C 24 34 6A 00 6A 00 8D 44 24 1C 50 FF 74 24 44 E8 ? ? ? ? A1 "
		                  "? ? ? ? 83 C4 10 66 0F EF C9 F3 0F 10 40 10 0F 2E C1 7A ? 0F 2F C1 75 ? 83 C4 24 5B 5E C3 "
		                  "F3 0F 10 64 24 18 F3 0F 10 74 24 14 0F 28 D4 F3 0F 10 AE A0 0D 00 00" ) };
	};

}

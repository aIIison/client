#include "keyboard_layout_sdl.h"
#include "library_functions_linux.h"

// the keyboard layout as the game's own SDL2 has it.
namespace p2sr::os {
	std::size_t keyboard_layout( layout_key_t* keys, std::size_t size ) noexcept {
		key_from_scancode_fn_t key_from_scancode;
		if( !find_function( loaded_library( sdl_library ), "SDL_GetKeyFromScancode", key_from_scancode ) )
			return 0;

		return layout_keys( read_sdl_layout( key_from_scancode ), keys, size );
	}
}

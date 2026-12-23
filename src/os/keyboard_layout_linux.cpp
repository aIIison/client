#include "keyboard_layout_sdl.h"

#include <dlfcn.h>

// the keyboard layout as the game's own SDL2 has it.
namespace p2sr::os {
	std::size_t keyboard_layout( layout_key_t* keys, std::size_t size ) noexcept {
		void* const library = dlopen( "libSDL2-2.0.so.0", RTLD_NOW | RTLD_NOLOAD );
		if( !library )
			return 0;

		const auto key_from_scancode =
		    reinterpret_cast< key_from_scancode_fn_t >( dlsym( library, "SDL_GetKeyFromScancode" ) );

		return key_from_scancode ? layout_keys( read_sdl_layout( key_from_scancode ), keys, size ) : 0;
	}
}

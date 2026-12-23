#include "display.h"

#include <dlfcn.h>

namespace p2sr::os {
	namespace {
		// SDL_DisplayMode from SDL2's public, stable ABI (SDL_video.h).
		struct sdl_display_mode_t {
			std::uint32_t m_format;
			int           m_width;
			int           m_height;
			int           m_refresh_rate;
			void*         m_driver_data;
		};

		using sdl_num_modes_fn_t = int ( * )( int display );
		using sdl_mode_fn_t      = int ( * )( int display, int index, sdl_display_mode_t* mode );
	}

	std::size_t display_sizes( display_size_t* sizes, std::size_t capacity ) noexcept {
		if( !sizes )
			return 0;

		// the game's own SDL2, never loaded here: without it there is no
		// display to ask (the tests, a server).
		void* sdl = dlopen( "libSDL2-2.0.so.0", RTLD_LAZY | RTLD_NOLOAD );
		if( !sdl )
			return 0;

		const auto mode_count = reinterpret_cast< sdl_num_modes_fn_t >( dlsym( sdl, "SDL_GetNumDisplayModes" ) );
		const auto mode_at    = reinterpret_cast< sdl_mode_fn_t >( dlsym( sdl, "SDL_GetDisplayMode" ) );

		// display 0 is the primary one; before SDL's video starts the count is negative.
		const int   modes = mode_count && mode_at ? mode_count( 0 ) : 0;
		std::size_t count{ };

		for( int index = 0; index < modes; ++index ) {
			sdl_display_mode_t mode{ };
			if( mode_at( 0, index, &mode ) != 0 )
				continue;

			if( mode.m_width >= min_display_width && mode.m_height >= min_display_height )
				add_display_size( sizes, capacity, count, mode.m_width, mode.m_height );
		}

		dlclose( sdl );

		return count;
	}
}

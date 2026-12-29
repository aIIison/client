#include "display.h"

#include "library_functions_linux.h"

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
	}

	std::size_t display_sizes( display_size_t* sizes, std::size_t capacity ) noexcept {
		if( !sizes )
			return 0;

		int ( *mode_count )( int display );
		int ( *mode_at )( int display, int index, sdl_display_mode_t* mode );

		// without the game's SDL2 there is no display to ask (the tests, a server).
		void* const sdl = loaded_library( sdl_library );
		if( !find_function( sdl, "SDL_GetNumDisplayModes", mode_count ) || !find_function( sdl, "SDL_GetDisplayMode", mode_at ) )
			return 0;

		// display 0 is the primary one; before SDL's video starts the count is negative.
		const int   modes = mode_count( 0 );
		std::size_t count{ };

		for( int index = 0; index < modes; ++index ) {
			sdl_display_mode_t mode{ };
			if( mode_at( 0, index, &mode ) != 0 )
				continue;

			if( mode.m_width >= min_display_width && mode.m_height >= min_display_height )
				add_display_size( sizes, capacity, count, mode.m_width, mode.m_height );
		}

		return count;
	}
}

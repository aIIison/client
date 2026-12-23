#include "display.h"

#include <Windows.h>

namespace p2sr::os {
	std::size_t display_sizes( display_size_t* sizes, std::size_t capacity ) noexcept {
		std::size_t count{ };

		if( !sizes )
			return count;

		// null names the primary display; each refresh rate and depth is its
		// own mode, so a size repeats.
		DEVMODEW mode{ };
		mode.dmSize = sizeof( mode );

		for( DWORD index = 0; EnumDisplaySettingsW( nullptr, index, &mode ); ++index ) {
			const auto width  = static_cast< std::int32_t >( mode.dmPelsWidth );
			const auto height = static_cast< std::int32_t >( mode.dmPelsHeight );
			if( width >= min_display_width && height >= min_display_height )
				add_display_size( sizes, capacity, count, width, height );
		}

		return count;
	}
}

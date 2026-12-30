#include "display.h"

#include <Windows.h>

namespace p2sr::os {
	std::int32_t refresh_rate( void* window ) noexcept {
		MONITORINFOEXW monitor{ };
		monitor.cbSize = sizeof( monitor );

		const HMONITOR on = MonitorFromWindow( static_cast< HWND >( window ), MONITOR_DEFAULTTONEAREST );
		if( !GetMonitorInfoW( on, &monitor ) )
			return 0;

		DEVMODEW mode{ };
		mode.dmSize = sizeof( mode );

		// 0 and 1 stand for the display's own default.
		if( !EnumDisplaySettingsW( monitor.szDevice, ENUM_CURRENT_SETTINGS, &mode ) || mode.dmDisplayFrequency <= 1 )
			return 0;

		return static_cast< std::int32_t >( mode.dmDisplayFrequency );
	}

	std::size_t display_sizes( display_size_t* sizes, std::size_t capacity ) noexcept {
		if( !sizes )
			return 0;

		// null names the primary display; each refresh rate and depth is its
		// own mode, so a size repeats.
		DEVMODEW mode{ };
		mode.dmSize = sizeof( mode );

		std::size_t count{ };

		for( DWORD index = 0; EnumDisplaySettingsW( nullptr, index, &mode ); ++index ) {
			const auto width  = static_cast< std::int32_t >( mode.dmPelsWidth );
			const auto height = static_cast< std::int32_t >( mode.dmPelsHeight );
			if( width >= min_display_width && height >= min_display_height )
				add_display_size( sizes, capacity, count, width, height );
		}

		return count;
	}
}

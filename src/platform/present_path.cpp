#include "present_path.h"

#include "vulkan/vulkan_api.h"

#include <algorithm>
#include <cstdio>
#include <iterator>

namespace p2sr {
	namespace {
		std::uint16_t clamp16( std::uint32_t value ) noexcept {
			return static_cast< std::uint16_t >( std::min< std::uint32_t >( value, 0xffff ) );
		}

		// D3DPRESENT_INTERVAL_* as refreshes per present: DEFAULT is ONE.
		std::uint8_t sync_interval( std::uint32_t interval ) noexcept {
			switch( interval ) {
			case D3DPRESENT_INTERVAL_IMMEDIATE:
				return 0;
			case D3DPRESENT_INTERVAL_TWO:
				return 2;
			case D3DPRESENT_INTERVAL_THREE:
				return 3;
			case D3DPRESENT_INTERVAL_FOUR:
				return 4;
			default:
				return 1;
			}
		}

		const char* window_text( const present_path_t& path, bool borderless ) noexcept {
			if( !path.m_windowed )
				return "fullscreen";

			return borderless ? "borderless window" : "window";
		}

		// the game never asks DXVK for vsync in a window; mat_vsync acts there through the
		// client's layer.
		const char* sync_text( const present_path_t& path ) noexcept {
			if( path.m_sync )
				return "vsync on";

			return path.m_windowed ? "no vsync asked (a window never asks for it)" : "vsync off";
		}
	}

	present_path_t present_path_of( const D3DPRESENT_PARAMETERS& parameters ) noexcept {
		present_path_t path{ };
		path.m_known    = true;
		path.m_windowed = parameters.Windowed != FALSE;
		path.m_width    = clamp16( parameters.BackBufferWidth );
		path.m_height   = clamp16( parameters.BackBufferHeight );
		path.m_refresh  = path.m_windowed ? 0 : clamp16( parameters.FullScreen_RefreshRateInHz );
		path.m_sync     = sync_interval( parameters.PresentationInterval );
		path.m_back_buffers =
		    static_cast< std::uint8_t >( std::min< std::uint32_t >( parameters.BackBufferCount, 0xff ) );

		return path;
	}

	std::uint64_t pack_present_path( const present_path_t& path ) noexcept {
		return ( path.m_known ? 1ull : 0ull ) | ( path.m_windowed ? 2ull : 0ull ) |
		       static_cast< std::uint64_t >( path.m_sync & 0x3f ) << 2 |
		       static_cast< std::uint64_t >( path.m_back_buffers ) << 8 |
		       static_cast< std::uint64_t >( path.m_refresh ) << 16 |
		       static_cast< std::uint64_t >( path.m_width ) << 32 | static_cast< std::uint64_t >( path.m_height ) << 48;
	}

	present_path_t unpack_present_path( std::uint64_t packed ) noexcept {
		present_path_t path{ };
		path.m_known        = ( packed & 1 ) != 0;
		path.m_windowed     = ( packed & 2 ) != 0;
		path.m_sync         = static_cast< std::uint8_t >( packed >> 2 & 0x3f );
		path.m_back_buffers = static_cast< std::uint8_t >( packed >> 8 );
		path.m_refresh      = static_cast< std::uint16_t >( packed >> 16 );
		path.m_width        = static_cast< std::uint16_t >( packed >> 32 );
		path.m_height       = static_cast< std::uint16_t >( packed >> 48 );

		return path;
	}

	std::uint32_t dxvk_frame_queue( const present_path_t& path ) noexcept {
		constexpr std::uint32_t dxvk_default_latency{ 3 };
		return std::min( dxvk_default_latency, std::max< std::uint32_t >( path.m_back_buffers, 1 ) + 1 );
	}

	void describe_present_path( const present_path_t& path, bool borderless, char* text, std::size_t size ) noexcept {
		if( !text || !size )
			return;

		if( !path.m_known ) {
			std::snprintf( text, size, "not known yet: the render hook hasn't seen the device" );
			return;
		}

		char refresh[ 24 ]{ };
		if( !path.m_windowed && path.m_refresh )
			std::snprintf( refresh, sizeof( refresh ), " at %u Hz", static_cast< unsigned >( path.m_refresh ) );

		std::snprintf( text, size, "%s %ux%u%s, %s, up to %u frames queued in DXVK", window_text( path, borderless ),
		               static_cast< unsigned >( path.m_width ), static_cast< unsigned >( path.m_height ), refresh,
		               sync_text( path ), static_cast< unsigned >( dxvk_frame_queue( path ) ) );
	}

	void describe_presented_mode( std::int32_t mode, bool window_vsync, bool fifo_possible, char* text,
	                              std::size_t size ) noexcept {
		if( !text || !size )
			return;

		if( mode < 0 ) {
			std::snprintf( text, size, "no present seen by the client's Vulkan layer" );
			return;
		}

		constexpr const char* names[]{ "IMMEDIATE", "MAILBOX", "FIFO", "FIFO_RELAXED" };
		const char*           name = mode < static_cast< std::int32_t >( std::size( names ) ) ? names[ mode ] : "another mode";

		if( window_vsync && mode == vk::VK_PRESENT_MODE_FIFO_KHR )
			std::snprintf( text, size, "presented in %s (mat_vsync in a window, through the client's Vulkan layer)",
			               name );
		else if( window_vsync && !fifo_possible )
			std::snprintf( text, size,
			               "presented in %s (mat_vsync can't apply in this window: its swapchain can't switch to FIFO)",
			               name );
		else
			std::snprintf( text, size, "presented in %s", name );
	}
}

#pragma once

#include "render/d3d9_api.h"

#include <cstddef>
#include <cstdint>

// the present path the game asked DXVK for, for p2sr_status: the
// swap chain's mode, size, refresh rate and sync interval, from the present
// parameters of the device's creation and of every Reset. what DXVK and the
// driver make of it (independent flip or a composed copy) only PresentMon
// sees (docs/benchmarking.md). portable, so the tests run it on both OSes.
namespace p2sr {
	struct present_path_t {
		bool          m_known;     // false until the render hook read the parameters
		bool          m_windowed;  // a window (borderless included) or exclusive fullscreen
		std::uint16_t m_width;     // back buffer size
		std::uint16_t m_height;
		std::uint16_t m_refresh;       // fullscreen refresh rate in Hz; 0 in a window
		std::uint8_t  m_sync;          // refreshes per present: 0 is immediate (no vsync)
		std::uint8_t  m_back_buffers;  // BackBufferCount as DXVK reads it (0 means 1)
	};

	// the parameters as the game passes them to CreateDevice or Reset.
	present_path_t present_path_of( const D3DPRESENT_PARAMETERS& parameters ) noexcept;

	// one word, so the render hook can publish it to another thread without a lock.
	std::uint64_t  pack_present_path( const present_path_t& path ) noexcept;
	present_path_t unpack_present_path( std::uint64_t packed ) noexcept;

	// frames DXVK's D3D9 Present lets the CPU queue ahead: its default
	// maximum frame latency (3), capped at BackBufferCount + 1 (docs/re/latency.md).
	std::uint32_t dxvk_frame_queue( const present_path_t& path ) noexcept;

	// the p2sr_status line's text, e.g. "fullscreen 1280x720 at 360 Hz,
	// vsync on, up to 2 frames queued in DXVK". borderless only says which
	// kind of window it is (the parameters can't tell).
	void describe_present_path( const present_path_t& path, bool borderless, char* text, std::size_t size ) noexcept;

	// what the game's Vulkan presents use, as the client's Vulkan layer saw
	// the last one: mode is its VkPresentModeKHR (-1 for none seen),
	// window_vsync whether mat_vsync asks for vsync in a window, and
	// fifo_possible whether the swapchain may switch to FIFO. e.g.
	// "presented in FIFO (mat_vsync in a window, through the client's
	// Vulkan layer)".
	void describe_presented_mode( std::int32_t mode, bool window_vsync, bool fifo_possible, char* text,
	                              std::size_t size ) noexcept;
}

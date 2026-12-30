#pragma once

#include <cstddef>
#include <cstdint>

// the display's supported sizes, for the Resolution list, and its refresh rate. not part of
// os.h; the implementations are display_windows.cpp (EnumDisplaySettings) and
// display_linux.cpp (SDL2, which owns the game's window there).
namespace p2sr::os {
	struct display_size_t {
		std::int32_t m_width;
		std::int32_t m_height;
	};

	// the refresh rate of the display a window is on, rounded to whole Hz; 0 when it isn't known.
	// it takes a few microseconds.
	std::int32_t refresh_rate( void* window ) noexcept;

	// more than any display offers once refresh rates and depths are folded.
	inline constexpr std::size_t max_display_sizes{ 64 };

	// sizes smaller than this are left out: no one runs the game in them.
	inline constexpr std::int32_t min_display_width{ 640 };
	inline constexpr std::int32_t min_display_height{ 480 };

	// the order of the list: by width, then height.
	inline bool smaller( const display_size_t& left, const display_size_t& right ) noexcept {
		if( left.m_width != right.m_width )
			return left.m_width < right.m_width;

		return left.m_height < right.m_height;
	}

	// adds a size to a list kept sorted by width, then height, without
	// duplicates. false when it is there already, the list is full or the
	// size isn't positive. portable, so both OSes and the tests share it.
	inline bool add_display_size( display_size_t* sizes, std::size_t capacity, std::size_t& count, std::int32_t width,
	                              std::int32_t height ) noexcept {
		if( !sizes || width <= 0 || height <= 0 )
			return false;

		const display_size_t added{ width, height };

		std::size_t place = 0;
		while( place < count && smaller( sizes[ place ], added ) )
			++place;

		// neither is smaller: the list has it.
		if( place < count && !smaller( added, sizes[ place ] ) )
			return false;

		if( count >= capacity )
			return false;

		// make room, then put it in its place.
		for( std::size_t index = count; index > place; --index )
			sizes[ index ] = sizes[ index - 1 ];

		sizes[ place ] = added;
		++count;

		return true;
	}

	// the sizes the primary display supports, deduplicated and sorted, at least min_display_width by
	// min_display_height; how many were written. 0 when they can't be read (no display; on Linux, SDL2
	// not loaded or its video not started). reads the OS's mode list, so never per frame.
	std::size_t display_sizes( display_size_t* sizes, std::size_t capacity ) noexcept;
}

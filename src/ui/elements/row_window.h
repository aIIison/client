#pragma once

#include <cstddef>
#include <cstdint>

namespace p2sr {
	// A child of a scrolling list of equally tall rows (pitch dp apart),
	// followed by a box it makes as tall as every row. The bound rows are
	// placed in that box at their own row (absolute, each a layout
	// boundary), so a row the window binds again lays out alone. A changed
	// serial centres index.
	// Every board list binds its rows through one.
	void register_row_window_element( );

	// rows the window moves at most a frame: a scroll rebinds a few rows a
	// frame, never the whole window at once.
	inline constexpr std::int32_t row_window_step{ 6 };

	// the first row a window of capacity rows (out of count) binds next,
	// while rows visible to end (one past the last) are in view: first
	// moved at most row_window_step rows toward the window centred on the
	// view, or that window at once when first no longer covers the view.
	std::int32_t row_window_first( std::int32_t count, std::int32_t capacity, std::int32_t first, std::int32_t visible,
	                               std::int32_t end ) noexcept;

	// the slot a window of capacity rows binds row in: a row keeps its slot
	// while the window slides, so only the rows that come into it change.
	inline std::size_t row_window_slot( std::int32_t row, std::int32_t capacity ) noexcept {
		return capacity > 0 && row >= 0 ? static_cast< std::size_t >( row % capacity ) : 0;
	}

	// the first row of a window of capacity rows (out of count) centred on
	// row, as a jump binds it before the list scrolls there.
	std::int32_t row_window_around( std::int32_t count, std::int32_t capacity, std::int32_t row ) noexcept;
}

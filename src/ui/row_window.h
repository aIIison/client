#pragma once

#include <cstdint>

namespace p2sr {
	// A child of a scrolling list of equally tall rows. Two spacers fill the
	// space above and below the bound rows. A changed serial centres index.
	// Every board list binds its rows through one (#1092, #1097).
	void register_row_window_element( );

	// the first row a window of capacity rows (out of count) binds, while
	// rows visible to end (one past the last) are in view: first while it
	// still covers them with a few spare rows on each side, so ordinary
	// wheel steps need no rebinding, else a window centred on the view.
	std::int32_t row_window_first( std::int32_t count, std::int32_t capacity, std::int32_t first, std::int32_t visible, std::int32_t end ) noexcept;

	// the first row of a window of capacity rows (out of count) centred on
	// row, as a jump binds it before the list scrolls there.
	std::int32_t row_window_around( std::int32_t count, std::int32_t capacity, std::int32_t row ) noexcept;
}

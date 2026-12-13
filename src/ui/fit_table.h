#pragma once

#include <cstdint>

namespace p2sr {
	// A chamber list's .table as <fit-table rows="{{ n }}">: its rows take
	// the tallest density they all fit at in the list's height (#1113),
	// worked out again only when the row count or that height changes, so
	// switching chapters at the same window size keeps the same rows. A list
	// too long even for .dense scrolls.
	void register_fit_table_element( );

	enum class table_density_t : std::uint8_t {
		roomy,    // .roomy: 56dp rows, larger type
		regular,  // the default 40dp rows
		dense,    // .dense: 36dp rows, scrolling when even these don't fit
	};

	// the density rows rows take in a list height_dp tall: the tallest whose
	// rows (and the 2dp gaps between them, components.rcss) fit.
	table_density_t table_density( std::int32_t rows, float height_dp ) noexcept;
}

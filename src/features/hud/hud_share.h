#pragma once

#include "hud.h"
#include "hud_layout.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// a HUD layout as a share (#616, share/share_code.h): its name, then every
// element of one layout by id with its setting as the layout keeps it
// (hud_options.h: placement and options), so a round trip gives back the
// same layout. Importing sets the elements it names into a layout; the
// others stay as they are, and ids this client doesn't have (a mod's) are
// left out. A practice-only element (#615) stays hidden outside the
// practice layout, as the registry keeps it. Pure functions on the
// registry, so the tests cover them without a UI.
namespace p2sr::hud {
	// the payload format this build writes and reads.
	inline constexpr std::int32_t share_version{ 1 };

	// the most elements a payload may hold.
	inline constexpr std::size_t max_shared_elements{ 512 };

	struct shared_element_t {
		std::string m_id;
		std::string m_setting;  // "1 top_right -0.025 0.044 size=120"
	};

	struct shared_layout_t {
		std::string                     m_name;
		std::vector< shared_element_t > m_elements;
	};

	// the payload: the name on the first line, then "<id> <setting>" for
	// each element, one per line.
	std::string write_shared( const shared_layout_t& layout );

	// false with the reason for a payload that isn't one: no elements, a bad
	// id or one named twice, a setting whose placement doesn't read, or more
	// than max_shared_elements. options an element doesn't have, or values
	// it doesn't take, are left to the import, which skips them.
	bool read_shared( const std::string& payload, shared_layout_t& layout, std::string& error );

	// one layout of the registry: every element in the registry's order.
	shared_layout_t share_layout( const HudRegistry& registry, layout_id_t layout, const std::string& name );

	// what import_layout did.
	struct shared_import_t {
		std::size_t m_placed{ };   // elements set from the layout
		std::size_t m_shown{ };    // of those, shown
		std::size_t m_unknown{ };  // ids this client doesn't have
		std::size_t m_held{ };     // practice-only elements kept hidden outside the practice layout
	};

	// sets each element the shared layout names into the registry's layout.
	shared_import_t import_layout( HudRegistry& registry, layout_id_t layout, const shared_layout_t& shared );
}

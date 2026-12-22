#pragma once

#include "hud_layout.h"
#include "hud_options.h"
#include "json.h"

#include <array>
#include <cstdint>
#include <string>
#include <vector>

// the HUD layouts' file, <user data>/hud_layouts.json: per layout
// its name and the elements that differ from their defaults, each with only
// the fields that differ, so a better default in a later release reaches
// every element the player left alone:
//
//   { "version": 1, "layouts": { "cm": { "name": "Mine", "elements": {
//       "timer": { "anchor": "bottom", "x": 0, "y": -0.104, "options": { "splits": 0 } } } } } }
//
// an element's fields: "shown" (true or false), "anchor" (anchor_name),
// "x" and "y" (the offset), and "options" by option id (a toggle true or
// false, a choice its id, a number itself). Pure functions on plain data,
// so the tests cover them without a UI.
namespace p2sr::hud {
	inline constexpr const char*  layouts_file_name{ "hud_layouts.json" };
	inline constexpr std::int64_t layouts_file_version{ 1 };

	// one layout as the file holds it: its name, and each element's fields
	// by id (an object), in the file's order. elements the client doesn't
	// have now (a mod's that isn't loaded) are kept as they are.
	struct stored_layout_t {
		std::string                  m_name;
		std::vector< std::string >   m_ids;
		std::vector< json::value_t > m_fields;
	};

	using stored_layouts_t = std::array< stored_layout_t, layout_count >;

	// false, leaving out empty, for text that isn't a version 1 file; a
	// layout, element or field that doesn't read is skipped.
	bool        read_layouts( const std::string& text, stored_layouts_t& out );
	std::string write_layouts( const stored_layouts_t& layouts );

	// the fields of a placement and its values that differ from the
	// fallback placement and the table's defaults; an object without
	// members when none do.
	json::value_t element_fields( const placement_t& placement, const placement_t& fallback,
	                              const option_table_t& table, const option_values_t& values );

	// the fields onto a placement and values (usually the defaults): a
	// field missing, of the wrong type, or with a value the element doesn't
	// take leaves what is there.
	void read_fields( const json::value_t& fields, const option_table_t& table, placement_t& placement,
	                  option_values_t& values );
}

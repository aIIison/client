#pragma once

#include "demo_entities.h"

#include <cstddef>
#include <cstdint>

// one networked value as a send prop packs it, and how an update says which
// prop comes next; for demo_entities.h's own files only.
namespace p2sr::demos {
	// reads one prop's value; false for a type it doesn't know.
	bool read_prop( message_bits_t& bits, const send_prop_t& prop, prop_value_t& value ) noexcept;

	// which prop follows the last one in an update; -1 at its end. new_way:
	// the update starts with the bit for short steps.
	std::int32_t read_field( message_bits_t& bits, std::int32_t last, bool new_way ) noexcept;
}

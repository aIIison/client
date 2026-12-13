#pragma once

#include "game_state.h"
#include "interfaces/datamap.h"
#include "interfaces/entity_field.h"

#include <cstddef>
#include <cstdint>
#include <vector>

// the server's entities as the trigger view draws them (#429,
// docs/re/map_triggers.md): each entity's names, its collision box in the
// world, and the outputs it fires at other entities, read through the
// entity's data map. read once per level, never per frame; the reading
// allocates.
namespace p2sr {
	// one output target of an entity: when the output fires, input reaches
	// every entity named target.
	struct map_output_t {
		char m_target[ 64 ];
		char m_input[ 48 ];
	};

	// one server entity. outputs are m_output_count entries of
	// map_entities_t::m_outputs from m_first_output.
	struct map_entity_t {
		char          m_class_name[ 48 ];
		char          m_target_name[ 64 ];
		bool          m_bounds;  // it has a collision box: m_center, m_size and m_yaw
		vector_t      m_center;  // the box's centre in the world
		vector_t      m_size;    // its full size on each axis, before the turn
		float         m_yaw;     // degrees about the vertical axis through the centre
		std::uint32_t m_first_output;
		std::uint32_t m_output_count;
	};

	struct map_entities_t {
		std::vector< map_entity_t > m_entities;
		std::vector< map_output_t > m_outputs;
	};

	// a field every entity has and that is an output: every output field
	// shares its save and restore operations.
	inline constexpr const char* known_output{ "m_OnUser1" };

	// the operations every output field shares, found by known_output in
	// the root of map's chain of base maps; null when it isn't there.
	const void* output_operations( const sdk::datamap_t* map ) noexcept;

	// the offset of the field called name in map or its base maps (not in
	// embedded fields), when it has that type; -1 when there is none (#402).
	std::ptrdiff_t field_offset( const sdk::datamap_t* map, const char* name, sdk::field_type_t type ) noexcept;

	// the same for a field of the structure embedded in map as outer, from
	// the start of what map describes (#653).
	std::ptrdiff_t embedded_field_offset( const sdk::datamap_t* map, const char* outer, const char* name, sdk::field_type_t type ) noexcept;

	// writes a float field of an entity, found by name in its data map the
	// first time and kept in field (every entity of the class has it at the
	// same place). false, nothing written, without the entity or the field.
	bool write_float_field( void* entity, const sdk::datamap_t* map, const char* name, sdk::entity_field_t< float >& field, float value ) noexcept;

	// appends entity, whose data map is map, to entities: its names, its
	// collision box (turned by its yaw) when it has one of a sensible size,
	// and the targets of every output field whose operations are outputs
	// (embedded fields included). nothing for an entity with neither.
	void read_map_entity( sdk::CBaseEntity* entity, const sdk::datamap_t* map, const void* outputs, map_entities_t& entities );
}

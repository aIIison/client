#pragma once

#include "game_state.h"
#include "interfaces/datamap.h"

#include <cstddef>
#include <cstdint>
#include <vector>

// the server's entities as the trigger view draws them (docs/re/map_triggers.md): each entity's names, its collision
// box in the world, and the outputs it fires at other entities, read through the entity's data map. read once per
// level, never per frame, because the reading allocates.
namespace p2sr {
	// one output target of an entity: when the output fires, input reaches every entity named target.
	struct map_output_t {
		char m_target[ 64 ];
		char m_input[ 48 ];
	};

	// one server entity. its outputs are m_output_count entries of map_entities_t::m_outputs, from m_first_output on.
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

	// a field every entity has that is an output.
	inline constexpr const char* known_output{ "m_OnUser1" };

	// the save and restore operations every output field shares, which tell outputs from other fields. they are
	// known_output's, in the root of map's chain of base maps; null when it isn't there.
	const void* output_operations( const sdk::datamap_t* map ) noexcept;

	// the offset of the field called name in map or its base maps, when it has that type; -1 when there is none. a
	// dotted name goes through the structures embedded in it: m_PortalLocal.m_hTractorBeam.
	std::ptrdiff_t field_offset( const sdk::datamap_t* map, const char* name, sdk::fieldtype_t type ) noexcept;

	// appends entity, whose data map is map, to entities: its names, its collision box when it has one of a sensible
	// size, and what its outputs fire at. outputs is output_operations( ); outputs inside embedded fields count too.
	// nothing is added for an entity with neither a box nor outputs.
	void read_map_entity( sdk::CBaseEntity* entity, const sdk::datamap_t* map, const void* outputs,
	                      map_entities_t& entities );
}

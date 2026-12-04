#pragma once

#include "game_state.h"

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

	// where the fields are, from the engine's signature file for this OS.
	struct entity_layout_t {
		std::ptrdiff_t m_class_name;      // string_t m_iClassname
		std::ptrdiff_t m_target_name;     // string_t m_iName
		std::ptrdiff_t m_abs_origin;      // Vector m_vecAbsOrigin
		std::ptrdiff_t m_abs_angles;      // QAngle m_angAbsRotation
		std::ptrdiff_t m_collision_mins;  // m_Collision.m_vecMins, in the entity's own axes
		std::ptrdiff_t m_collision_maxs;  // m_Collision.m_vecMaxs
		std::size_t    m_field_size;      // sizeof( typedescription_t )
		std::ptrdiff_t m_field_map;       // typedescription_t::td, an embedded field's data map
	};

	// the public SDK's data map layouts (datamap.h) that hold on both
	// compilers: datamap_t's fields, the first fields of typedescription_t,
	// an output's action list after its variant_t, and CEventAction's
	// string_t target and input and its next pointer (docs/re/map_triggers.md).
	namespace data_map {
		inline constexpr std::ptrdiff_t fields{ 0x0 };       // typedescription_t* dataDesc
		inline constexpr std::ptrdiff_t field_count{ 0x4 };  // int dataNumFields
		inline constexpr std::ptrdiff_t base_map{ 0xc };     // datamap_t* baseMap

		inline constexpr std::ptrdiff_t field_type{ 0x0 };         // fieldtype_t fieldType
		inline constexpr std::ptrdiff_t field_name{ 0x4 };         // const char* fieldName
		inline constexpr std::ptrdiff_t field_offset{ 0x8 };       // int fieldOffset
		inline constexpr std::ptrdiff_t field_operations{ 0x14 };  // ISaveRestoreOps* pSaveRestoreOps

		inline constexpr std::int32_t field_embedded{ 10 };  // FIELD_EMBEDDED
		inline constexpr std::int32_t field_float{ 1 };      // FIELD_FLOAT
		inline constexpr std::int32_t field_character{ 8 };  // FIELD_CHARACTER
		inline constexpr std::int32_t field_handle{ 13 };    // FIELD_EHANDLE

		inline constexpr std::ptrdiff_t output_actions{ 0x14 };  // CBaseEntityOutput::m_ActionList
		inline constexpr std::ptrdiff_t action_target{ 0x0 };    // CEventAction::m_iTarget
		inline constexpr std::ptrdiff_t action_input{ 0x4 };     // CEventAction::m_iTargetInput
		inline constexpr std::ptrdiff_t action_next{ 0x18 };     // CEventAction::m_pNext

		// a field every entity has and that is an output: every output
		// field shares its save and restore operations.
		inline constexpr const char* known_output{ "m_OnUser1" };

		// how deep embedded fields and base maps are followed, and how many
		// targets one output may have, so a damaged map can't loop.
		inline constexpr std::size_t max_depth{ 32 };
		inline constexpr std::size_t max_actions{ 64 };
	}

	// the operations every output field shares, found by known_output in
	// the root of map's chain of base maps; null when it isn't there.
	const void* output_operations( const entity_layout_t& layout, const void* map ) noexcept;

	// the offset of the field called name in map or its base maps (not in
	// embedded fields), when it has that type; -1 when there is none (#402).
	std::ptrdiff_t field_offset( const entity_layout_t& layout, const void* map, const char* name, std::int32_t type ) noexcept;

	// the same for a field of the structure embedded in map as outer, from
	// the start of what map describes (#653).
	std::ptrdiff_t embedded_field_offset( const entity_layout_t& layout, const void* map, const char* outer, const char* name, std::int32_t type ) noexcept;

	// appends entity, whose data map is map, to entities: its names, its
	// collision box (turned by its yaw) when it has one of a sensible size,
	// and the targets of every output field whose operations are outputs
	// (embedded fields included). nothing for an entity with neither.
	void read_map_entity( const entity_layout_t& layout, const void* entity, const void* map, const void* outputs, map_entities_t& entities );
}

#include "map_entities.h"

#include "maths.h"
#include "text.h"

#include <cmath>
#include <cstring>

namespace p2sr {
	namespace {
		// a box larger than the map's limits on any axis, or flat on one, is no trigger (the world, a sky camera's
		// leftovers).
		constexpr float min_box_size{ 0.5f };
		constexpr float max_box_size{ 32768.0f };

		// how deep embedded fields and base maps are followed, and how many targets one output may have, so a damaged
		// map can't loop.
		constexpr std::size_t max_depth{ 32 };
		constexpr std::size_t max_actions{ 64 };

		// how many fields map has; 0 when that isn't believable, as a data map has a few hundred at most.
		std::int32_t field_count( const sdk::datamap_t* map ) noexcept {
			const bool believable = map->dataDesc && map->dataNumFields > 0 && map->dataNumFields < 4096;
			return believable ? map->dataNumFields : 0;
		}

		bool filled( const char* text ) noexcept {
			return text && text[ 0 ];
		}

		// everything one output fires at.
		void add_actions( const sdk::CBaseEntityOutput& output, map_entities_t& entities ) {
			const sdk::CEventAction* action = output.m_ActionList;

			for( std::size_t count = 0; action && count < max_actions; ++count, action = action->m_pNext ) {
				// an action without a target or an input does nothing.
				if( !filled( action->m_iTarget ) || !filled( action->m_iTargetInput ) )
					continue;

				map_output_t added{ };
				copy_text( added.m_target, action->m_iTarget );
				copy_text( added.m_input, action->m_iTargetInput );
				entities.m_outputs.push_back( added );
			}
		}

		// every output field of map and its base maps, at base (the entity, or an embedded field inside it).
		void add_outputs( const std::uint8_t* base, const sdk::datamap_t* map, const void* outputs,
		                  map_entities_t& entities, std::size_t depth ) {
			for( ; map && depth < max_depth; map = map->baseMap, ++depth ) {
				const std::int32_t count = field_count( map );

				for( std::int32_t index = 0; index < count; ++index ) {
					const sdk::typedescription_t& field = map->dataDesc[ index ];
					const std::uint8_t*           at    = base + field.fieldOffset;

					// an output, or a structure that may have some inside.
					if( field.pSaveRestoreOps == outputs )
						add_actions( *reinterpret_cast< const sdk::CBaseEntityOutput* >( at ), entities );
					else if( field.fieldType == sdk::fieldtype_t::embedded_type )
						add_outputs( at, field.td, outputs, entities, depth + 1 );
				}
			}
		}

		// the field called name, length characters long, in map or its base maps, when it has that type.
		const sdk::typedescription_t* find_field( const sdk::datamap_t* map, const char* name, std::size_t length,
		                                          sdk::fieldtype_t type ) noexcept {
			for( std::size_t depth = 0; map && depth < max_depth; map = map->baseMap, ++depth ) {
				const std::int32_t count = field_count( map );

				for( std::int32_t index = 0; index < count; ++index ) {
					const sdk::typedescription_t& field = map->dataDesc[ index ];
					if( field.fieldName && std::strncmp( field.fieldName, name, length ) == 0 &&
					    field.fieldName[ length ] == '\0' )
						return field.fieldType == type ? &field : nullptr;
				}
			}

			return nullptr;
		}

		bool sensible( float size ) noexcept {
			return size >= min_box_size && size <= max_box_size;
		}

		// the entity's collision box in the world, when it has one of a sensible size.
		void read_box( sdk::CBaseEntity* entity, map_entity_t& box ) {
			const vector_t mins = entity->m_vecMins( );
			const vector_t maxs = entity->m_vecMaxs( );
			box.m_size          = { maxs.m_x - mins.m_x, maxs.m_y - mins.m_y, maxs.m_z - mins.m_z };

			box.m_bounds = sensible( box.m_size.m_x ) && sensible( box.m_size.m_y ) && sensible( box.m_size.m_z );
			if( !box.m_bounds )
				return;

			const vector_t angles = entity->m_angAbsRotation( );
			box.m_yaw             = std::isfinite( angles.m_y ) ? angles.m_y : 0.0f;

			// the box is in the entity's own axes, around its origin, turned by its yaw.
			const vector_t origin   = entity->m_vecAbsOrigin( );
			const float    middle_x = ( mins.m_x + maxs.m_x ) / 2.0f;
			const float    middle_y = ( mins.m_y + maxs.m_y ) / 2.0f;
			const float    middle_z = ( mins.m_z + maxs.m_z ) / 2.0f;
			const float    radians  = box.m_yaw * pi / 180.0f;
			const float    cosine   = std::cos( radians );
			const float    sine     = std::sin( radians );

			box.m_center.m_x = origin.m_x + middle_x * cosine - middle_y * sine;
			box.m_center.m_y = origin.m_y + middle_x * sine + middle_y * cosine;
			box.m_center.m_z = origin.m_z + middle_z;
		}
	}

	const void* output_operations( const sdk::datamap_t* map ) noexcept {
		// the root of the chain is CBaseEntity's map.
		for( std::size_t depth = 0; map && map->baseMap && depth < max_depth; ++depth )
			map = map->baseMap;

		if( !map || map->baseMap )
			return nullptr;

		const std::int32_t count = field_count( map );

		for( std::int32_t index = 0; index < count; ++index ) {
			const sdk::typedescription_t& field = map->dataDesc[ index ];
			if( field.fieldName && std::strcmp( field.fieldName, known_output ) == 0 )
				return field.pSaveRestoreOps;
		}

		return nullptr;
	}

	std::ptrdiff_t field_offset( const sdk::datamap_t* map, const char* name, sdk::fieldtype_t type ) noexcept {
		if( !name )
			return -1;

		// each part before a dot is a structure embedded in the one before it.
		std::ptrdiff_t start = 0;

		while( const char* dot = std::strchr( name, '.' ) ) {
			const sdk::typedescription_t* embedded = find_field( map, name, static_cast< std::size_t >( dot - name ),
			                                                     sdk::fieldtype_t::embedded_type );
			if( !embedded )
				return -1;

			start += embedded->fieldOffset;
			map  = embedded->td;
			name = dot + 1;
		}

		const sdk::typedescription_t* field = find_field( map, name, std::strlen( name ), type );
		return field ? start + field->fieldOffset : -1;
	}

	void read_map_entity( sdk::CBaseEntity* entity, const sdk::datamap_t* map, const void* outputs,
	                      map_entities_t& entities ) {
		if( !entity )
			return;

		map_entity_t added{ };
		copy_text( added.m_class_name, entity->m_iClassname( ) );
		copy_text( added.m_target_name, entity->m_iName( ) );

		read_box( entity, added );

		// its outputs follow those of the entities before it.
		const std::size_t first = entities.m_outputs.size( );

		if( outputs && map )
			add_outputs( reinterpret_cast< const std::uint8_t* >( entity ), map, outputs, entities, 0 );

		added.m_first_output = static_cast< std::uint32_t >( first );
		added.m_output_count = static_cast< std::uint32_t >( entities.m_outputs.size( ) - first );
		if( added.m_bounds || added.m_output_count != 0 )
			entities.m_entities.push_back( added );
	}
}

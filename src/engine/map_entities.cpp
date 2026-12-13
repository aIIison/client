#include "map_entities.h"

#include "text.h"

#include <cmath>
#include <cstring>

namespace p2sr {
	namespace {
		// a box larger than the map's limits on any axis, or flat on one, is
		// no trigger (the world, a sky camera's leftovers).
		constexpr float min_box_size{ 0.5f };
		constexpr float max_box_size{ 32768.0f };

		// how deep embedded fields and base maps are followed, and how many
		// targets one output may have, so a damaged map can't loop.
		constexpr std::size_t max_depth{ 32 };
		constexpr std::size_t max_actions{ 64 };

		std::int32_t field_count( const sdk::datamap_t* map ) noexcept {
			// a data map has a few hundred fields at most.
			return map->dataDesc && map->dataNumFields > 0 && map->dataNumFields < 4096 ? map->dataNumFields : 0;
		}

		void add_actions( const sdk::CBaseEntityOutput& output, map_entities_t& entities ) {
			const sdk::CEventAction* action = output.m_ActionList;
			for( std::size_t count = 0; action && count < max_actions; ++count, action = action->m_pNext ) {
				const char* target = action->m_iTarget;
				const char* input  = action->m_iTargetInput;
				if( target && target[ 0 ] && input && input[ 0 ] ) {
					map_output_t added{ };
					copy_text( added.m_target, target );
					copy_text( added.m_input, input );
					entities.m_outputs.push_back( added );
				}
			}
		}

		// every output field of map and its base maps, at base (the entity,
		// or an embedded field inside it).
		void add_outputs( const std::uint8_t* base, const sdk::datamap_t* map, const void* outputs, map_entities_t& entities, std::size_t depth ) {
			for( ; map && depth < max_depth; map = map->baseMap, ++depth ) {
				const std::int32_t count = field_count( map );
				for( std::int32_t index = 0; index < count; ++index ) {
					const sdk::typedescription_t& field = map->dataDesc[ index ];
					const std::uint8_t*           at    = base + field.fieldOffset;
					if( field.pSaveRestoreOps == outputs )
						add_actions( *reinterpret_cast< const sdk::CBaseEntityOutput* >( at ), entities );
					else if( field.fieldType == sdk::field_type_t::embedded_type )
						add_outputs( at, field.td, outputs, entities, depth + 1 );
				}
			}
		}

		// the field called name in map or its base maps, when it has that type.
		const sdk::typedescription_t* find_field( const sdk::datamap_t* map, const char* name, sdk::field_type_t type ) noexcept {
			if( !name )
				return nullptr;

			for( std::size_t depth = 0; map && depth < max_depth; map = map->baseMap, ++depth ) {
				const std::int32_t count = field_count( map );
				for( std::int32_t index = 0; index < count; ++index ) {
					const sdk::typedescription_t& field = map->dataDesc[ index ];
					if( field.fieldName && std::strcmp( field.fieldName, name ) == 0 )
						return field.fieldType == type ? &field : nullptr;
				}
			}

			return nullptr;
		}

		bool sensible( float size ) noexcept {
			return size >= min_box_size && size <= max_box_size;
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

	std::ptrdiff_t field_offset( const sdk::datamap_t* map, const char* name, sdk::field_type_t type ) noexcept {
		const sdk::typedescription_t* field = find_field( map, name, type );
		return field ? field->fieldOffset : -1;
	}

	bool write_float_field( void* entity, const sdk::datamap_t* map, const char* name, sdk::entity_field_t< float >& field, float value ) noexcept {
		if( !entity )
			return false;
		if( !field.known( ) )
			field = field_offset( map, name, sdk::field_type_t::float_type );
		if( !field.known( ) )
			return false;

		field.of( entity ) = value;
		return true;
	}

	std::ptrdiff_t embedded_field_offset( const sdk::datamap_t* map, const char* outer, const char* name, sdk::field_type_t type ) noexcept {
		const sdk::typedescription_t* embedded = find_field( map, outer, sdk::field_type_t::embedded_type );
		if( !embedded )
			return -1;

		const std::ptrdiff_t inner = field_offset( embedded->td, name, type );
		return inner < 0 ? -1 : embedded->fieldOffset + inner;
	}

	void read_map_entity( sdk::CBaseEntity* entity, const sdk::datamap_t* map, const void* outputs, map_entities_t& entities ) {
		if( !entity )
			return;

		map_entity_t added{ };
		copy_text( added.m_class_name, entity->m_iClassname( ) );
		copy_text( added.m_target_name, entity->m_iName( ) );

		// the box is in the entity's own axes, around its origin, turned by its yaw.
		const vector_t mins = entity->m_vecMins( );
		const vector_t maxs = entity->m_vecMaxs( );
		added.m_size        = { maxs.m_x - mins.m_x, maxs.m_y - mins.m_y, maxs.m_z - mins.m_z };
		added.m_bounds      = sensible( added.m_size.m_x ) && sensible( added.m_size.m_y ) && sensible( added.m_size.m_z );
		if( added.m_bounds ) {
			const vector_t origin = entity->m_vecAbsOrigin( );
			const vector_t angles = entity->m_angAbsRotation( );
			const vector_t middle{ ( mins.m_x + maxs.m_x ) / 2.0f, ( mins.m_y + maxs.m_y ) / 2.0f, ( mins.m_z + maxs.m_z ) / 2.0f };
			const float    yaw    = std::isfinite( angles.m_y ) ? angles.m_y : 0.0f;
			const float    radian = yaw * 3.14159265f / 180.0f;
			const float    cosine = std::cos( radian );
			const float    sine   = std::sin( radian );
			added.m_yaw           = yaw;
			added.m_center        = { origin.m_x + middle.m_x * cosine - middle.m_y * sine, origin.m_y + middle.m_x * sine + middle.m_y * cosine, origin.m_z + middle.m_z };
		}

		const std::size_t first = entities.m_outputs.size( );
		if( outputs && map )
			add_outputs( reinterpret_cast< const std::uint8_t* >( entity ), map, outputs, entities, 0 );
		added.m_first_output = static_cast< std::uint32_t >( first );
		added.m_output_count = static_cast< std::uint32_t >( entities.m_outputs.size( ) - first );
		if( added.m_bounds || added.m_output_count != 0 )
			entities.m_entities.push_back( added );
	}
}

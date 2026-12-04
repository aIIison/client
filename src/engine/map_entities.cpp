#include "map_entities.h"

#include "address.h"
#include "text.h"

#include <cmath>
#include <cstring>

namespace p2sr {
	namespace {
		// a box larger than the map's limits on any axis, or flat on one, is
		// no trigger (the world, a sky camera's leftovers).
		constexpr float min_box_size{ 0.5f };
		constexpr float max_box_size{ 32768.0f };

		template < typename value_t >
		value_t read( const void* base, std::ptrdiff_t offset ) noexcept {
			return Address{ base }.at< value_t >( offset );
		}

		const void* field_at( const entity_layout_t& layout, const void* map, std::int32_t index ) noexcept {
			const auto* fields = read< const std::uint8_t* >( map, data_map::fields );
			return fields ? fields + static_cast< std::size_t >( index ) * layout.m_field_size : nullptr;
		}

		std::int32_t field_count( const void* map ) noexcept {
			const std::int32_t count = read< std::int32_t >( map, data_map::field_count );
			// a data map has a few hundred fields at most.
			return count > 0 && count < 4096 ? count : 0;
		}

		void add_actions( const void* output, map_entities_t& entities ) {
			const void* action = read< const void* >( output, data_map::output_actions );
			for( std::size_t count = 0; action && count < data_map::max_actions; ++count ) {
				const char* target = read< const char* >( action, data_map::action_target );
				const char* input  = read< const char* >( action, data_map::action_input );
				if( target && target[ 0 ] && input && input[ 0 ] ) {
					map_output_t added{ };
					copy_text( added.m_target, target );
					copy_text( added.m_input, input );
					entities.m_outputs.push_back( added );
				}
				action = read< const void* >( action, data_map::action_next );
			}
		}

		// every output field of map and its base maps, at base (the entity,
		// or an embedded field inside it).
		void add_outputs( const entity_layout_t& layout, const std::uint8_t* base, const void* map, const void* outputs, map_entities_t& entities, std::size_t depth ) {
			for( ; map && depth < data_map::max_depth; map = read< const void* >( map, data_map::base_map ), ++depth ) {
				const std::int32_t count = field_count( map );
				for( std::int32_t index = 0; index < count; ++index ) {
					const void*         field  = field_at( layout, map, index );
					const std::int32_t  offset = read< std::int32_t >( field, data_map::field_offset );
					const std::uint8_t* at     = base + offset;
					if( read< const void* >( field, data_map::field_operations ) == outputs )
						add_actions( at, entities );
					else if( read< std::int32_t >( field, data_map::field_type ) == data_map::field_embedded )
						add_outputs( layout, at, read< const void* >( field, layout.m_field_map ), outputs, entities, depth + 1 );
				}
			}
		}

		// the field called name in map or its base maps, when it has that type.
		const void* find_field( const entity_layout_t& layout, const void* map, const char* name, std::int32_t type ) noexcept {
			if( layout.m_field_size == 0 || !name )
				return nullptr;

			for( std::size_t depth = 0; map && depth < data_map::max_depth; map = read< const void* >( map, data_map::base_map ), ++depth ) {
				const std::int32_t count = field_count( map );
				for( std::int32_t index = 0; index < count; ++index ) {
					const void* field = field_at( layout, map, index );
					const char* named = read< const char* >( field, data_map::field_name );
					if( named && std::strcmp( named, name ) == 0 )
						return read< std::int32_t >( field, data_map::field_type ) == type ? field : nullptr;
				}
			}

			return nullptr;
		}

		bool sensible( float size ) noexcept {
			return size >= min_box_size && size <= max_box_size;
		}
	}

	const void* output_operations( const entity_layout_t& layout, const void* map ) noexcept {
		if( layout.m_field_size == 0 )
			return nullptr;

		// the root of the chain is CBaseEntity's map.
		for( std::size_t depth = 0; map && depth < data_map::max_depth; ++depth ) {
			const void* base = read< const void* >( map, data_map::base_map );
			if( base ) {
				map = base;
				continue;
			}

			const std::int32_t count = field_count( map );
			for( std::int32_t index = 0; index < count; ++index ) {
				const void* field = field_at( layout, map, index );
				const char* name  = read< const char* >( field, data_map::field_name );
				if( name && std::strcmp( name, data_map::known_output ) == 0 )
					return read< const void* >( field, data_map::field_operations );
			}
			return nullptr;
		}

		return nullptr;
	}

	std::ptrdiff_t field_offset( const entity_layout_t& layout, const void* map, const char* name, std::int32_t type ) noexcept {
		const void* field = find_field( layout, map, name, type );
		return field ? read< std::int32_t >( field, data_map::field_offset ) : -1;
	}

	std::ptrdiff_t embedded_field_offset( const entity_layout_t& layout, const void* map, const char* outer, const char* name, std::int32_t type ) noexcept {
		const void* embedded = find_field( layout, map, outer, data_map::field_embedded );
		if( !embedded )
			return -1;

		const std::ptrdiff_t inner = field_offset( layout, read< const void* >( embedded, layout.m_field_map ), name, type );
		return inner < 0 ? -1 : read< std::int32_t >( embedded, data_map::field_offset ) + inner;
	}

	void read_map_entity( const entity_layout_t& layout, const void* entity, const void* map, const void* outputs, map_entities_t& entities ) {
		if( !entity )
			return;

		map_entity_t added{ };
		copy_text( added.m_class_name, read< const char* >( entity, layout.m_class_name ) );
		copy_text( added.m_target_name, read< const char* >( entity, layout.m_target_name ) );

		// the box is in the entity's own axes, around its origin, turned by its yaw.
		const vector_t mins = read< vector_t >( entity, layout.m_collision_mins );
		const vector_t maxs = read< vector_t >( entity, layout.m_collision_maxs );
		added.m_size        = { maxs.m_x - mins.m_x, maxs.m_y - mins.m_y, maxs.m_z - mins.m_z };
		added.m_bounds      = sensible( added.m_size.m_x ) && sensible( added.m_size.m_y ) && sensible( added.m_size.m_z );
		if( added.m_bounds ) {
			const vector_t origin = read< vector_t >( entity, layout.m_abs_origin );
			const vector_t angles = read< vector_t >( entity, layout.m_abs_angles );
			const vector_t middle{ ( mins.m_x + maxs.m_x ) / 2.0f, ( mins.m_y + maxs.m_y ) / 2.0f, ( mins.m_z + maxs.m_z ) / 2.0f };
			const float    yaw    = std::isfinite( angles.m_y ) ? angles.m_y : 0.0f;
			const float    radian = yaw * 3.14159265f / 180.0f;
			const float    cosine = std::cos( radian );
			const float    sine   = std::sin( radian );
			added.m_yaw           = yaw;
			added.m_center        = { origin.m_x + middle.m_x * cosine - middle.m_y * sine, origin.m_y + middle.m_x * sine + middle.m_y * cosine, origin.m_z + middle.m_z };
		}

		const std::size_t first = entities.m_outputs.size( );
		if( outputs && map && layout.m_field_size != 0 )
			add_outputs( layout, static_cast< const std::uint8_t* >( entity ), map, outputs, entities, 0 );
		added.m_first_output = static_cast< std::uint32_t >( first );
		added.m_output_count = static_cast< std::uint32_t >( entities.m_outputs.size( ) - first );
		if( added.m_bounds || added.m_output_count != 0 )
			entities.m_entities.push_back( added );
	}
}

#include "server/datamap.h"

#include <cstring>

namespace p2sr::sdk {
	namespace {
		// the field called name, length characters long, in map or its base maps, when it has that type.
		const typedescription_t* find_field( const datamap_t* map, const char* name, std::size_t length,
		                                     fieldtype_t type ) noexcept {
			for( std::size_t depth = 0; map && depth < max_map_depth; map = map->baseMap, ++depth ) {
				const std::int32_t count = field_count( map );

				for( std::int32_t index = 0; index < count; ++index ) {
					const typedescription_t& field = map->dataDesc[ index ];
					if( field.fieldName && std::strncmp( field.fieldName, name, length ) == 0 &&
					    field.fieldName[ length ] == '\0' )
						return field.fieldType == type ? &field : nullptr;
				}
			}

			return nullptr;
		}
	}

	std::int32_t field_count( const datamap_t* map ) noexcept {
		const bool believable = map->dataDesc && map->dataNumFields > 0 && map->dataNumFields < 4096;
		return believable ? map->dataNumFields : 0;
	}

	const datamap_t* root_map( const datamap_t* map ) noexcept {
		for( std::size_t depth = 0; map && map->baseMap && depth < max_map_depth; ++depth )
			map = map->baseMap;

		return map && !map->baseMap ? map : nullptr;
	}

	std::ptrdiff_t field_offset( const datamap_t* map, const char* name, fieldtype_t type ) noexcept {
		if( !name )
			return -1;

		// each part before a dot is a structure embedded in the one before it.
		std::ptrdiff_t start = 0;

		while( const char* dot = std::strchr( name, '.' ) ) {
			const typedescription_t* embedded = find_field( map, name, static_cast< std::size_t >( dot - name ),
			                                                fieldtype_t::embedded_type );
			if( !embedded )
				return -1;

			start += embedded->fieldOffset;
			map  = embedded->td;
			name = dot + 1;
		}

		const typedescription_t* field = find_field( map, name, std::strlen( name ), type );
		return field ? start + field->fieldOffset : -1;
	}
}

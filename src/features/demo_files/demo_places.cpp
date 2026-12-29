#include "demo_entities.h"
#include "map_io.h"
#include "worldsize.h"

#include <cstring>

// where a demo's entities are in the world: their origins, cell-coded or whole, through the parents they hang on.
namespace p2sr::demos {
	namespace {
		// which parts of a cell-coded origin a packet has sent: its cell
		// bits, the three cells and the offset in them.
		constexpr std::uint8_t known_bits{ 1u << 0 };
		constexpr std::uint8_t known_cells{ 7u << 1 };
		constexpr std::uint8_t known_offset{ 1u << 4 };
		constexpr std::uint8_t known_cell_origin{ known_bits | known_cells | known_offset };

		// more parents than any map's entity has; a loop of them ends here.
		constexpr int most_parents{ 16 };

		// the axis of m_cellX, m_cellY or m_cellZ; -1 for any other prop.
		int cell_axis( const char* name ) noexcept {
			if( std::strncmp( name, "m_cell", 6 ) != 0 )
				return -1;

			const char letter = name[ 6 ];

			if( letter < 'X' || letter > 'Z' || name[ 7 ] != '\0' )
				return -1;

			return letter - 'X';
		}

		// one axis of a place: its parent's origin and its own offset, turned by a row of the parent's angles.
		float turned( float origin, const float ( &row )[ 3 ], const vector_t& offset ) noexcept {
			return origin + row[ 0 ] * offset.m_x + row[ 1 ] * offset.m_y + row[ 2 ] * offset.m_z;
		}
	}

	float cell_coordinate( std::int64_t cell, std::int64_t cell_bits, float offset ) noexcept {
		return static_cast< float >( cell * ( std::int64_t{ 1 } << ( cell_bits & 31 ) ) ) - sdk::MAX_COORD_FLOAT + offset;
	}

	// -- one entity's origin --

	bool entity_origin_t::take( const send_prop_t& prop, const prop_value_t& value ) noexcept {
		const char* name = prop.m_name.c_str( );

		// the origin, or the offset in its cell.
		if( std::strcmp( name, "m_vecOrigin" ) == 0 ) {
			m_origin     = value.m_vector;
			m_cell_coded = cell_coded( prop );
			m_known |= known_offset;
			return true;
		}

		// how big a cell is.
		if( std::strcmp( name, "m_cellbits" ) == 0 ) {
			m_cell_bits = value.m_integer;
			m_known |= known_bits;
			return true;
		}

		// which cell it is in, on one axis.
		const int axis = cell_axis( name );

		if( axis < 0 )
			return false;

		m_cells[ axis ] = value.m_integer;
		m_known |= static_cast< std::uint8_t >( 1u << ( 1 + axis ) );

		return true;
	}

	bool entity_origin_t::position( vector_t& position ) const noexcept {
		// a whole one is there once it was sent.
		if( !m_cell_coded ) {
			position = m_origin;
			return ( m_known & known_offset ) != 0;
		}

		// a cell-coded one needs all its parts.
		if( ( m_known & known_cell_origin ) != known_cell_origin )
			return false;

		position.m_x = cell_coordinate( m_cells[ 0 ], m_cell_bits, m_origin.m_x );
		position.m_y = cell_coordinate( m_cells[ 1 ], m_cell_bits, m_origin.m_y );
		position.m_z = cell_coordinate( m_cells[ 2 ], m_cell_bits, m_origin.m_z );

		return true;
	}

	// -- every entity's place --

	bool EntityPlaces::take( std::int32_t entity, const send_prop_t& prop, const prop_value_t& value ) {
		place_t& place = m_places[ entity ];

		if( place.m_origin.take( prop, value ) )
			return true;

		if( prop.m_name == "m_angRotation" )
			place.m_angles = value.m_vector;
		else if( prop.m_name == "moveparent" )
			place.m_parent = handle_index( value );
		else if( prop.m_name == "m_iParentAttachment" )
			place.m_attached = value.m_integer != 0;
		else if( prop.m_name == "m_ptOrigin" ) {
			place.m_world    = value.m_vector;
			place.m_in_world = true;
		}
		else
			return false;

		return true;
	}

	bool EntityPlaces::position( std::int32_t entity, vector_t& position ) const {
		// the entity's place, from the one the loop is at.
		vector_t at{ };

		for( int depth = 0; depth < most_parents; ++depth ) {
			const auto found = m_places.find( entity );

			if( found == m_places.end( ) )
				return false;

			const place_t& place = found->second;

			// did it send its place in the world itself?
			if( depth == 0 && place.m_in_world ) {
				position = place.m_world;
				return true;
			}

			// go one parent up.
			vector_t origin{ };

			if( !place.m_origin.position( origin ) )
				return false;

			const turn_t turn = turn_of( place.m_angles );

			at = { turned( origin.m_x, turn.m_rows[ 0 ], at ), turned( origin.m_y, turn.m_rows[ 1 ], at ),
			       turned( origin.m_z, turn.m_rows[ 2 ], at ) };

			// without a parent, that is the world.
			if( place.m_parent < 0 ) {
				position = at;
				return true;
			}

			// only the parent's animation says where its attachment is.
			if( place.m_attached )
				return false;

			entity = place.m_parent;
		}

		return false;
	}

	void EntityPlaces::forget( std::int32_t entity ) {
		m_places.erase( entity );
	}
}

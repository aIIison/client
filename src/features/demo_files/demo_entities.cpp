#include "demo_entities.h"

#include "demo_reader.h"
#include "demos/demos.h"
#include "map_io.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <set>
#include <utility>

namespace p2sr::demos {
	namespace {
		// a send prop's flags (19 bits in network protocol 2001).
		constexpr std::uint32_t flag_unsigned      = 1u << 0;
		constexpr std::uint32_t flag_coord         = 1u << 1;
		constexpr std::uint32_t flag_no_scale      = 1u << 2;
		constexpr std::uint32_t flag_normal        = 1u << 5;
		constexpr std::uint32_t flag_exclude       = 1u << 6;
		constexpr std::uint32_t flag_inside_array  = 1u << 8;
		constexpr std::uint32_t flag_collapsible   = 1u << 11;
		constexpr std::uint32_t flag_coord_mp      = 1u << 12;
		constexpr std::uint32_t flag_coord_mp_low  = 1u << 13;
		constexpr std::uint32_t flag_coord_mp_int  = 1u << 14;
		constexpr std::uint32_t flag_cell          = 1u << 15;
		constexpr std::uint32_t flag_cell_low      = 1u << 16;
		constexpr std::uint32_t flag_cell_int      = 1u << 17;
		constexpr std::uint32_t flag_changes_often = 1u << 18;
		constexpr std::size_t   flag_bits{ 19 };
		// a prop that changes often goes with the props of this priority.
		constexpr std::uint32_t often_priority{ 64 };
		constexpr std::size_t   max_entities{ 2048 };
		constexpr std::int32_t  last_field{ 0xFFF };

		float read_float_prop( message_bits_t& bits, const send_prop_t& prop ) noexcept {
			const std::uint32_t flags = prop.m_flags;

			if( flags & flag_coord )
				return bits.read_coord( );

			if( flags & ( flag_coord_mp | flag_coord_mp_low | flag_coord_mp_int ) )
				return bits.read_coord_mp( ( flags & flag_coord_mp_int ) != 0, ( flags & flag_coord_mp_low ) != 0 );

			if( flags & flag_no_scale )
				return bits.read_float( );

			if( flags & flag_normal )
				return bits.read_normal( );

			if( flags & ( flag_cell | flag_cell_low | flag_cell_int ) )
				return bits.read_cell( prop.m_bits, ( flags & flag_cell_int ) != 0, ( flags & flag_cell_low ) != 0 );

			const std::uint32_t value = bits.read( prop.m_bits );
			const double        steps = std::ldexp( 1.0, static_cast< int >( prop.m_bits ) ) - 1.0;

			return prop.m_low +
			       static_cast< float >( ( prop.m_high - prop.m_low ) * ( steps > 0.0 ? value / steps : 0.0 ) );
		}

		// reads one prop's value; value gets whole numbers and strings.
		bool read_prop( message_bits_t& bits, const send_prop_t& prop, prop_value_t& value ) noexcept {
			switch( prop.m_type ) {
			case prop_int:
				value.m_integer = ( prop.m_flags & flag_unsigned )
				                      ? static_cast< std::int64_t >( bits.read( prop.m_bits ) )
				                      : bits.read_signed( prop.m_bits );
				return true;

			case prop_float:
				value.m_float = read_float_prop( bits, prop );
				return true;
			case prop_vector:
				value.m_vector.m_x = read_float_prop( bits, prop );
				value.m_vector.m_y = read_float_prop( bits, prop );

				if( prop.m_flags & flag_normal ) {
					const bool  negative = bits.bit( );
					const float square   = value.m_vector.m_x * value.m_vector.m_x +
					                     value.m_vector.m_y * value.m_vector.m_y;

					value.m_vector.m_z = square < 1.0f ? std::sqrt( 1.0f - square ) : 0.0f;

					if( negative )
						value.m_vector.m_z = -value.m_vector.m_z;
				} else
					value.m_vector.m_z = read_float_prop( bits, prop );
				return true;
			case prop_vector_xy:
				value.m_vector.m_x = read_float_prop( bits, prop );
				value.m_vector.m_y = read_float_prop( bits, prop );
				return true;
			case prop_string: {
				const std::uint32_t length = bits.read( 9 );
				std::uint32_t       kept{ };

				for( std::uint32_t letter = 0; letter < length; ++letter ) {
					const auto read = static_cast< char >( bits.read( 8 ) );

					if( kept + 1 < sizeof( value.m_text ) )
						value.m_text[ kept++ ] = read;
				}

				value.m_text[ kept ] = '\0';
				return true;
			}
			case prop_array: {
				if( !prop.m_element )
					return false;

				const std::uint32_t count = bits.read( floor_log2( prop.m_elements ) + 1 );
				prop_value_t        element{ };

				for( std::uint32_t index = 0; index < count && !bits.over( ); ++index ) {
					if( !read_prop( bits, *prop.m_element, element ) )
						return false;
				}

				return true;
			}
			case prop_int64: {
				const std::uint32_t low  = bits.read( prop.m_bits < 32 ? prop.m_bits : 32 );
				const std::uint32_t high = prop.m_bits > 32 ? bits.read( prop.m_bits - 32 ) : 0u;

				value.m_integer = static_cast< std::int64_t >( static_cast< std::uint64_t >( high ) << 32 | low );
				return true;
			}
			default:
				return false;
			}
		}

		// which prop follows the last: the next, or a step of 3, 7, 9, 11 or 14 bits.
		std::int32_t read_field( message_bits_t& bits, std::int32_t last, bool new_way ) noexcept {
			if( new_way && bits.bit( ) )
				return last + 1;

			std::uint32_t step{ };

			if( new_way && bits.bit( ) )
				step = bits.read( 3 );
			else {
				step = bits.read( 7 );

				switch( step & 96u ) {
				case 32:
					step = ( step & ~96u ) | bits.read( 2 ) << 5;
					break;
				case 64:
					step = ( step & ~96u ) | bits.read( 4 ) << 5;
					break;
				case 96:
					step = ( step & ~96u ) | bits.read( 7 ) << 5;
					break;
				default:
					break;
				}
			}

			if( step == static_cast< std::uint32_t >( last_field ) )
				return -1;

			return last + 1 + static_cast< std::int32_t >( step );
		}

		using exclude_t = std::pair< std::string, std::string >;

		// how the server orders a class's props (docs/re/coop.md): a table's
		// props after those of the tables it holds that aren't collapsible.
		struct flattener_t {
			const std::vector< send_table_t >&                    m_tables;
			const std::unordered_map< std::string, std::size_t >& m_index;
			std::set< exclude_t >                                 m_excluded;
			std::vector< const send_prop_t* >&                    m_flat;
			int                                                   m_depth{ };

			const send_table_t* find( const std::string& name ) const {
				const auto found = m_index.find( name );
				return found == m_index.end( ) ? nullptr : &m_tables[ found->second ];
			}

			bool gather( const send_table_t& table ) {
				if( ++m_depth > 64 )
					return false;

				for( const send_prop_t& prop : table.m_props ) {
					if( prop.m_flags & flag_exclude )
						m_excluded.insert( { prop.m_table, prop.m_name } );
					else if( prop.m_type == prop_data_table ) {
						const send_table_t* held = find( prop.m_table );

						if( !held || !gather( *held ) )
							return false;
					}
				}

				--m_depth;

				return true;
			}

			bool iterate( const send_table_t& table, std::vector< const send_prop_t* >& props ) {
				if( ++m_depth > 64 )
					return false;

				for( const send_prop_t& prop : table.m_props ) {
					if( ( prop.m_flags & flag_exclude ) || m_excluded.count( { table.m_name, prop.m_name } ) != 0 )
						continue;

					if( prop.m_type == prop_data_table ) {
						const send_table_t* held = find( prop.m_table );

						if( !held )
							return false;

						if( !( ( prop.m_flags & flag_collapsible ) ? iterate( *held, props ) : build( *held ) ) )
							return false;
					} else if( !( prop.m_flags & flag_inside_array ) )
						props.push_back( &prop );
				}

				--m_depth;

				return true;
			}

			bool build( const send_table_t& table ) {
				std::vector< const send_prop_t* > props;

				if( !iterate( table, props ) )
					return false;

				m_flat.insert( m_flat.end( ), props.begin( ), props.end( ) );

				return true;
			}
		};

		// then by priority, lowest first, a prop that changes often among the
		// often priority's, each group in the order it was in.
		void sort_by_priority( std::vector< const send_prop_t* >& flat ) {
			std::set< std::uint32_t > priorities{ often_priority };

			for( const send_prop_t* prop : flat )
				priorities.insert( prop->m_priority );

			std::size_t start{ };

			for( const std::uint32_t priority : priorities ) {
				for( std::size_t current = start; current < flat.size( ); ++current ) {
					const send_prop_t& prop = *flat[ current ];

					if( prop.m_priority == priority ||
					    ( priority == often_priority && ( prop.m_flags & flag_changes_often ) ) ) {
						std::swap( flat[ start ], flat[ current ] );
						++start;
					}
				}
			}
		}
	}

	bool cell_coded( const send_prop_t& prop ) noexcept {
		return ( prop.m_flags & ( flag_cell | flag_cell_low | flag_cell_int ) ) != 0;
	}

	std::int32_t handle_index( const prop_value_t& value ) noexcept {
		return static_cast< std::uint64_t >( value.m_integer ) == no_handle
		           ? -1
		           : static_cast< std::int32_t >( value.m_integer & handle_index_mask );
	}

	float cell_coordinate( std::int64_t cell, std::int64_t cell_bits, float offset ) noexcept {
		return static_cast< float >( cell * ( std::int64_t{ 1 } << ( cell_bits & 31 ) ) ) - cell_origin + offset;
	}

	namespace {
		// which parts of a cell-coded origin a packet has sent: its cell
		// bits, the three cells and the offset in them.
		constexpr std::uint8_t known_bits{ 1u << 0 };
		constexpr std::uint8_t known_cells{ 7u << 1 };
		constexpr std::uint8_t known_offset{ 1u << 4 };
		constexpr std::uint8_t known_cell_origin{ known_bits | known_cells | known_offset };
		// more parents than any map's entity has; a loop of them ends here.
		constexpr int most_parents{ 16 };
	}

	bool entity_origin_t::take( const send_prop_t& prop, const prop_value_t& value ) noexcept {
		const char* name = prop.m_name.c_str( );

		if( std::strcmp( name, "m_vecOrigin" ) == 0 ) {
			m_origin     = value.m_vector;
			m_cell_coded = cell_coded( prop );
			m_known |= known_offset;
			return true;
		}

		if( std::strcmp( name, "m_cellbits" ) == 0 ) {
			m_cell_bits = value.m_integer;
			m_known |= known_bits;
			return true;
		}

		if( std::strncmp( name, "m_cell", 6 ) == 0 && name[ 6 ] >= 'X' && name[ 6 ] <= 'Z' && name[ 7 ] == '\0' ) {
			const int axis  = name[ 6 ] - 'X';
			m_cells[ axis ] = value.m_integer;
			m_known |= static_cast< std::uint8_t >( 1u << ( 1 + axis ) );
			return true;
		}

		return false;
	}

	bool entity_origin_t::position( vector_t& position ) const noexcept {
		if( !m_cell_coded ) {
			position = m_origin;
			return ( m_known & known_offset ) != 0;
		}

		if( ( m_known & known_cell_origin ) != known_cell_origin )
			return false;

		position = { cell_coordinate( m_cells[ 0 ], m_cell_bits, m_origin.m_x ),
		             cell_coordinate( m_cells[ 1 ], m_cell_bits, m_origin.m_y ),
		             cell_coordinate( m_cells[ 2 ], m_cell_bits, m_origin.m_z ) };

		return true;
	}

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
		} else
			return false;

		return true;
	}

	bool EntityPlaces::position( std::int32_t entity, vector_t& position ) const {
		vector_t at{ };  // the entity, from the one the loop is at

		for( int depth = 0; depth < most_parents; ++depth ) {
			const auto found = m_places.find( entity );

			if( found == m_places.end( ) )
				return false;

			const place_t& place = found->second;

			if( depth == 0 && place.m_in_world ) {
				position = place.m_world;
				return true;
			}

			vector_t origin{ };

			if( !place.m_origin.position( origin ) )
				return false;

			const turn_t turn = turn_of( place.m_angles );
			at                = { origin.m_x + turn.m_rows[ 0 ][ 0 ] * at.m_x + turn.m_rows[ 0 ][ 1 ] * at.m_y +
			                          turn.m_rows[ 0 ][ 2 ] * at.m_z,
			                      origin.m_y + turn.m_rows[ 1 ][ 0 ] * at.m_x + turn.m_rows[ 1 ][ 1 ] * at.m_y +
			                          turn.m_rows[ 1 ][ 2 ] * at.m_z,
			                      origin.m_z + turn.m_rows[ 2 ][ 0 ] * at.m_x + turn.m_rows[ 2 ][ 1 ] * at.m_y +
			                          turn.m_rows[ 2 ][ 2 ] * at.m_z };

			if( place.m_parent < 0 ) {
				position = at;
				return true;
			}

			if( place.m_attached )
				return false;

			entity = place.m_parent;
		}

		return false;
	}

	void EntityPlaces::forget( std::int32_t entity ) {
		m_places.erase( entity );
	}

	bool DemoEntities::read_tables( const std::uint8_t* body, std::size_t size ) {
		m_tables.clear( );
		m_table_index.clear( );
		m_class_tables.clear( );
		m_class_names.clear( );
		m_flat.clear( );
		m_flat_built.clear( );
		m_entity_classes.assign( max_entities, -1 );

		message_bits_t bits{ body, size * 8, 0 };

		while( bits.bit( ) && !bits.over( ) ) {
			send_table_t table{ };
			bits.skip( 1 );  // needs a decoder

			char text[ 256 ];
			bits.read_string( text, sizeof( text ) );
			table.m_name = text;

			const std::uint32_t count = bits.read( 10 );

			for( std::uint32_t index = 0; index < count && !bits.over( ); ++index ) {
				send_prop_t prop{ };
				prop.m_type = bits.read( 5 );
				bits.read_string( text, sizeof( text ) );
				prop.m_name     = text;
				prop.m_flags    = bits.read( flag_bits );
				prop.m_priority = bits.read( 8 );

				if( prop.m_type == prop_data_table || ( prop.m_flags & flag_exclude ) ) {
					bits.read_string( text, sizeof( text ) );
					prop.m_table = text;
				} else if( prop.m_type == prop_array )
					prop.m_elements = bits.read( 10 );
				else {
					prop.m_low  = bits.read_float( );
					prop.m_high = bits.read_float( );
					prop.m_bits = bits.read( 7 );
				}
				table.m_props.push_back( std::move( prop ) );
			}

			m_table_index[ table.m_name ] = m_tables.size( );
			m_tables.push_back( std::move( table ) );
		}

		const std::uint32_t classes = bits.read( 16 );
		m_class_tables.assign( classes, m_tables.size( ) );
		m_class_names.assign( classes, { } );

		for( std::uint32_t index = 0; index < classes && !bits.over( ); ++index ) {
			char                name[ 256 ], table[ 256 ];
			const std::uint32_t id = bits.read( 16 );

			bits.read_string( name, sizeof( name ) );
			bits.read_string( table, sizeof( table ) );

			const auto found = m_table_index.find( table );

			if( id < classes && found != m_table_index.end( ) ) {
				m_class_tables[ id ] = found->second;
				m_class_names[ id ]  = name;
			}
		}

		if( bits.over( ) || classes == 0 ) {
			m_tables.clear( );
			return false;
		}

		// an array's values are read as the prop before it in its table.
		for( send_table_t& table : m_tables ) {
			for( std::size_t index = 1; index < table.m_props.size( ); ++index ) {
				if( table.m_props[ index ].m_type == prop_array )
					table.m_props[ index ].m_element = &table.m_props[ index - 1 ];
			}
		}

		m_class_bits = floor_log2( classes ) + 1;
		m_flat.resize( classes );
		m_flat_built.assign( classes, false );

		return true;
	}

	const std::vector< const send_prop_t* >* DemoEntities::flat_props( std::uint32_t server_class ) {
		if( server_class >= m_class_tables.size( ) || m_class_tables[ server_class ] >= m_tables.size( ) )
			return nullptr;

		if( !m_flat_built[ server_class ] ) {
			m_flat_built[ server_class ] = true;

			std::vector< const send_prop_t* >& flat = m_flat[ server_class ];
			flattener_t                        flattener{ m_tables, m_table_index, { }, flat };
			const send_table_t&                root = m_tables[ m_class_tables[ server_class ] ];

			if( !flattener.gather( root ) || !flattener.build( root ) )
				flat.clear( );

			sort_by_priority( flat );
		}

		const std::vector< const send_prop_t* >& flat = m_flat[ server_class ];

		return flat.empty( ) ? nullptr : &flat;
	}

	const char* DemoEntities::entity_class( std::int32_t entity ) const noexcept {
		if( entity < 0 || static_cast< std::size_t >( entity ) >= m_entity_classes.size( ) )
			return nullptr;

		const std::int32_t server_class = m_entity_classes[ static_cast< std::size_t >( entity ) ];

		return server_class < 0 || static_cast< std::size_t >( server_class ) >= m_class_names.size( )
		           ? nullptr
		           : m_class_names[ static_cast< std::size_t >( server_class ) ].c_str( );
	}

	bool DemoEntities::read_props( message_bits_t& bits, std::int32_t entity, std::uint32_t server_class,
	                               bool followed ) {
		const std::vector< const send_prop_t* >* flat = flat_props( server_class );

		if( !flat )
			return false;

		const bool   new_way = bits.bit( );
		std::int32_t field{ -1 };
		prop_value_t value{ };

		for( ;; ) {
			field = read_field( bits, field, new_way );

			if( field < 0 )
				return true;

			if( static_cast< std::size_t >( field ) >= flat->size( ) || bits.over( ) )
				return false;

			const send_prop_t& prop = *( *flat )[ static_cast< std::size_t >( field ) ];
			value.m_integer         = 0;
			value.m_float           = 0.0f;
			value.m_vector          = { };
			value.m_text[ 0 ]       = '\0';

			if( !read_prop( bits, prop, value ) )
				return false;

			if( followed && m_visit )
				m_visit( m_context, entity, prop, value );
		}
	}

	bool DemoEntities::read_table_frame( const frame_t& frame ) {
		if( frame.m_command == command_data_tables )
			return read_tables( frame.m_body, frame.m_body_size );

		if( frame.m_command == command_string_table )
			return read_string_tables( frame.m_body, frame.m_body_size );

		return true;
	}

	bool DemoEntities::read_string_tables( const std::uint8_t* body, std::size_t size ) {
		m_baselines.clear( );
		m_baseline_keys.clear( );

		message_bits_t      bits{ body, size * 8, 0 };
		const std::uint32_t tables = bits.read( 8 );

		for( std::uint32_t table = 0; table < tables && !bits.over( ); ++table ) {
			char name[ 64 ];
			bits.read_string( name, sizeof( name ) );

			const bool baselines = std::strcmp( name, "instancebaseline" ) == 0;

			// the server's strings, then the client's.
			for( int side = 0; side < 2; ++side ) {
				if( side == 1 && !bits.bit( ) )
					break;

				const std::uint32_t strings = bits.read( 16 );

				for( std::uint32_t string = 0; string < strings && !bits.over( ); ++string ) {
					char key[ 256 ];
					bits.read_string( key, sizeof( key ) );

					if( baselines && side == 0 )
						m_baseline_keys.emplace_back( key );

					if( !bits.bit( ) )
						continue;

					const std::uint32_t length = bits.read( 16 );

					if( baselines && side == 0 ) {
						std::string data( length, '\0' );

						for( char& byte : data )
							byte = static_cast< char >( bits.read( 8 ) );

						char*               end{ };
						const unsigned long server_class = std::strtoul( key, &end, 10 );

						if( end != key && *end == '\0' )
							m_baselines[ static_cast< std::uint32_t >( server_class ) ] = std::move( data );
					} else
						bits.skip( static_cast< std::size_t >( length ) * 8 );
				}
			}
		}

		return !bits.over( );
	}

	void DemoEntities::take_string_table( const net_message_t& message ) {
		if( message.m_type == net_create_string_table ) {
			if( std::strcmp( message.m_table_name, "instancebaseline" ) == 0 && !message.m_fixed_size ) {
				m_baseline_table      = m_string_tables;
				m_baseline_entry_bits = floor_log2( message.m_max_entries );
			}

			++m_string_tables;
			return;
		}

		if( message.m_type != net_update_string_table ||
		    static_cast< std::int32_t >( message.m_table ) != m_baseline_table )
			return;

		// engine.dll's update reader (docs/re/coop.md, "A string table's
		// update"): a dictionary bit, then each changed entry: the next
		// index or its own, its key (new, or the start of one of the last 32
		// keys of the update and the rest), and its data's bytes.
		message_bits_t bits = message.m_data;

		if( bits.bit( ) )  // keys from a dictionary: not used for this table
			return;

		std::vector< std::string > history;
		std::int32_t               entry{ -1 };

		for( std::uint32_t changed = 0; changed < message.m_updated && !bits.over( ); ++changed ) {
			entry = bits.bit( ) ? entry + 1 : static_cast< std::int32_t >( bits.read( m_baseline_entry_bits ) );

			if( entry < 0 || static_cast< std::size_t >( entry ) >= max_entities )
				return;

			const auto at = static_cast< std::size_t >( entry );

			if( at >= m_baseline_keys.size( ) )
				m_baseline_keys.resize( at + 1 );

			if( bits.bit( ) ) {
				std::string key;

				if( bits.bit( ) ) {
					const std::uint32_t earlier = bits.read( 5 );
					const std::uint32_t length  = bits.read( 5 );

					if( earlier < history.size( ) )
						key = history[ earlier ].substr( 0, length );
				}

				char rest[ 256 ];
				bits.read_string( rest, sizeof( rest ) );
				m_baseline_keys[ at ] = key + rest;
			}

			if( bits.bit( ) ) {
				std::string data( bits.read( 14 ), '\0' );

				for( char& byte : data )
					byte = static_cast< char >( bits.read( 8 ) );

				char*               end{ };
				const char*         key          = m_baseline_keys[ at ].c_str( );
				const unsigned long server_class = std::strtoul( key, &end, 10 );

				if( end != key && *end == '\0' )
					m_baselines[ static_cast< std::uint32_t >( server_class ) ] = std::move( data );
			}

			history.push_back( m_baseline_keys[ at ].substr( 0, 31 ) );

			if( history.size( ) > 32 )
				history.erase( history.begin( ) );
		}
	}

	bool DemoEntities::read_entities( const net_message_t& message ) {
		if( m_tables.empty( ) )
			return false;

		message_bits_t bits = message.m_data;
		std::int32_t   entity{ -1 };

		for( std::uint32_t update = 0; update < message.m_updated; ++update ) {
			entity += 1 + static_cast< std::int32_t >( bits.read_index_step( ) );

			if( entity < 0 || static_cast< std::size_t >( entity ) >= max_entities || bits.over( ) )
				return false;

			if( bits.bit( ) ) {  // leaves the view, maybe for good
				const bool deleted = bits.bit( );

				if( deleted )
					m_entity_classes[ static_cast< std::size_t >( entity ) ] = -1;

				if( m_leave )
					m_leave( m_context, entity, deleted );

				continue;
			}

			const bool entering = bits.bit( );

			if( entering ) {  // its class and serial
				m_entity_classes[ static_cast< std::size_t >( entity ) ] =
				    static_cast< std::int32_t >( bits.read( m_class_bits ) );
				bits.skip( 10 );
			}

			const std::int32_t server_class = m_entity_classes[ static_cast< std::size_t >( entity ) ];
			const bool         followed     = entity == m_followed || m_followed == every_entity;

			if( entering && followed && server_class >= 0 ) {
				const auto baseline = m_baselines.find( static_cast< std::uint32_t >( server_class ) );

				if( baseline != m_baselines.end( ) ) {
					message_bits_t from{ reinterpret_cast< const std::uint8_t* >( baseline->second.data( ) ),
					                     baseline->second.size( ) * 8, 0 };
					m_from_baseline = true;
					read_props( from, entity, static_cast< std::uint32_t >( server_class ), true );
					m_from_baseline = false;
				}
			}

			if( server_class < 0 ||
			    !read_props( bits, entity, static_cast< std::uint32_t >( server_class ), followed ) )
				return false;
		}

		return !bits.over( );
	}

	namespace {
		struct walking_t {
			DemoEntities& m_entities;
			std::int32_t  m_tick;
			bool          m_failed;
		};

		bool on_walked_message( void* context, const net_message_t& message ) {
			auto& walking = *static_cast< walking_t* >( context );

			if( message.m_type == net_tick )
				walking.m_tick = static_cast< std::int32_t >( message.m_tick );
			else if( message.m_type == net_create_string_table || message.m_type == net_update_string_table )
				walking.m_entities.take_string_table( message );
			else if( message.m_type == net_packet_entities && walking.m_entities.has_tables( ) &&
			         !walking.m_entities.read_entities( message ) ) {
				walking.m_failed = true;
				return false;
			}

			return true;
		}

		bool walk_frame( walking_t& walking, const frame_t& frame, entity_packet_fn_t packet, void* context ) {
			walking.m_failed = !walking.m_entities.read_table_frame( frame );

			if( frame.m_command == command_signon || frame.m_command == command_packet ) {
				if( !walk_messages( frame.m_body, frame.m_body_size, &on_walked_message, &walking ) )
					walking.m_failed = true;
				else
					packet( context, walking.m_tick );
			}

			return !walking.m_failed;
		}
	}

	bool walk_entity_packets( const std::uint8_t* bytes, std::size_t size, DemoEntities& entities,
	                          entity_packet_fn_t packet, void* context ) {
		walking_t     walking{ entities, -1, false };
		demo_header_t header{ };
		const bool    walked = parse_header( bytes, size, header ) &&
		                    walk_frames( bytes, size, header_size, false, [ & ]( const frame_t& frame ) {
			                    return walk_frame( walking, frame, packet, context );
		                    } );

		return walked && !walking.m_failed;
	}
}

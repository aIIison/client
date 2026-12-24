#include "demo_send_props.h"

#include <set>
#include <string>
#include <utility>

// the server's send tables from a demo's data tables frame, and the order the server sends each class's props in.
namespace p2sr::demos {
	namespace {
		// a prop that changes often goes with the props of this priority.
		constexpr std::uint32_t often_priority{ 64 };
		// tables hold each other at most this deep; deeper is a broken file.
		constexpr int most_depth{ 64 };

		// -- reading --

		send_prop_t read_send_prop( message_bits_t& bits ) {
			char        text[ 256 ];
			send_prop_t prop{ };

			// what every prop has.
			prop.m_type = bits.read( 5 );
			bits.read_string( text, sizeof( text ) );
			prop.m_name     = text;
			prop.m_flags    = bits.read( sdk::SPROP_NUMFLAGBITS_NETWORKED );
			prop.m_priority = bits.read( 8 );

			// then the table it names, an array's size, or its value's range and bits.
			if( prop.m_type == sdk::DPT_DataTable || ( prop.m_flags & sdk::SPROP_EXCLUDE ) ) {
				bits.read_string( text, sizeof( text ) );
				prop.m_table = text;
			}
			else if( prop.m_type == sdk::DPT_Array )
				prop.m_elements = bits.read( 10 );
			else {
				prop.m_low  = bits.read_float( );
				prop.m_high = bits.read_float( );
				prop.m_bits = bits.read( 7 );
			}

			return prop;
		}

		send_table_t read_send_table( message_bits_t& bits ) {
			send_table_t table{ };

			// whether it needs a decoder doesn't matter here.
			bits.skip( 1 );

			char name[ 256 ];
			bits.read_string( name, sizeof( name ) );
			table.m_name = name;

			const std::uint32_t count = bits.read( 10 );

			for( std::uint32_t index = 0; index < count && !bits.over( ); ++index )
				table.m_props.push_back( read_send_prop( bits ) );

			return table;
		}

		// an array's values are read as the prop before it in its table.
		void link_arrays( send_table_t& table ) noexcept {
			for( std::size_t index = 1; index < table.m_props.size( ); ++index ) {
				if( table.m_props[ index ].m_type == sdk::DPT_Array )
					table.m_props[ index ].m_element = &table.m_props[ index - 1 ];
			}
		}

		// -- the order --

		using exclude_t = std::pair< std::string, std::string >;

		// how the server orders a class's props (docs/re/coop.md): a table's
		// props after those of the tables it holds that aren't collapsible.
		// first gather( ), then build( ); false for tables that don't fit together.
		struct flattener_t {
			// the props that the table, and those it holds, leave out.
			bool gather( const send_table_t& table ) {
				if( ++m_depth > most_depth )
					return false;

				for( const send_prop_t& prop : table.m_props ) {
					if( prop.m_flags & sdk::SPROP_EXCLUDE ) {
						m_excluded.insert( { prop.m_table, prop.m_name } );
						continue;
					}

					if( prop.m_type != sdk::DPT_DataTable )
						continue;

					const send_table_t* held = find( prop.m_table );

					if( !held || !gather( *held ) )
						return false;
				}

				--m_depth;

				return true;
			}

			// the table's props, after those of the tables it holds.
			bool build( const send_table_t& table ) {
				std::vector< const send_prop_t* > props;

				if( !iterate( table, props ) )
					return false;

				m_flat.insert( m_flat.end( ), props.begin( ), props.end( ) );

				return true;
			}

			// the table's own props, with those of the collapsible tables it holds, to props.
			bool iterate( const send_table_t& table, std::vector< const send_prop_t* >& props ) {
				if( ++m_depth > most_depth )
					return false;

				for( const send_prop_t& prop : table.m_props ) {
					// is it left out?
					if( ( prop.m_flags & sdk::SPROP_EXCLUDE ) ||
					    m_excluded.count( { table.m_name, prop.m_name } ) != 0 )
						continue;

					// a table it holds: into this one, or built on its own.
					if( prop.m_type == sdk::DPT_DataTable ) {
						if( !add_held( prop, props ) )
							return false;

						continue;
					}

					// an array's element comes with its array.
					if( !( prop.m_flags & sdk::SPROP_INSIDEARRAY ) )
						props.push_back( &prop );
				}

				--m_depth;

				return true;
			}

			bool add_held( const send_prop_t& prop, std::vector< const send_prop_t* >& props ) {
				const send_table_t* held = find( prop.m_table );

				if( !held )
					return false;

				return ( prop.m_flags & sdk::SPROP_COLLAPSIBLE ) ? iterate( *held, props ) : build( *held );
			}

			const send_table_t* find( const std::string& name ) const {
				const auto found = m_index.find( name );
				return found == m_index.end( ) ? nullptr : &m_tables[ found->second ];
			}

			// every table, and where each is by its name.
			const std::vector< send_table_t >&                    m_tables;
			const std::unordered_map< std::string, std::size_t >& m_index;

			// the props in order.
			std::vector< const send_prop_t* >& m_flat;

			// the props left out, as table and name.
			std::set< exclude_t > m_excluded{ };

			int m_depth{ };
		};

		// then by priority, lowest first, a prop that changes often among the
		// often priority's. by swapping: a stable sort would order them differently.
		void sort_by_priority( std::vector< const send_prop_t* >& flat ) {
			// which priorities are there?
			std::set< std::uint32_t > priorities{ often_priority };

			for( const send_prop_t* prop : flat )
				priorities.insert( prop->m_priority );

			// each one's props move up to the end of the group before.
			std::size_t start{ };

			for( const std::uint32_t priority : priorities ) {
				for( std::size_t current = start; current < flat.size( ); ++current ) {
					const send_prop_t& prop  = *flat[ current ];
					const bool         often = priority == often_priority && ( prop.m_flags & sdk::SPROP_CHANGES_OFTEN );

					if( prop.m_priority != priority && !often )
						continue;

					std::swap( flat[ start ], flat[ current ] );
					++start;
				}
			}
		}
	}

	bool DemoEntities::read_tables( const std::uint8_t* body, std::size_t size ) {
		// nothing of the tables before stays.
		m_tables.clear( );
		m_table_index.clear( );
		m_class_tables.clear( );
		m_class_names.clear( );
		m_flat.clear( );
		m_flat_built.clear( );
		m_entity_classes.assign( max_entities, -1 );

		message_bits_t bits{ body, size * 8, 0 };

		// each table, by its name.
		while( bits.bit( ) && !bits.over( ) ) {
			send_table_t table            = read_send_table( bits );
			m_table_index[ table.m_name ] = m_tables.size( );
			m_tables.push_back( std::move( table ) );
		}

		// then the classes that use them.
		const std::uint32_t classes = read_classes( bits );

		if( bits.over( ) || classes == 0 ) {
			m_tables.clear( );
			return false;
		}

		for( send_table_t& table : m_tables )
			link_arrays( table );

		// each class's props are put in order when they are first asked for.
		m_class_bits = floor_log2( classes ) + 1;
		m_flat.resize( classes );
		m_flat_built.assign( classes, false );

		return true;
	}

	std::uint32_t DemoEntities::read_classes( message_bits_t& bits ) {
		const std::uint32_t classes = bits.read( 16 );

		// a class that isn't named has no table.
		m_class_tables.assign( classes, m_tables.size( ) );
		m_class_names.assign( classes, { } );

		for( std::uint32_t index = 0; index < classes && !bits.over( ); ++index ) {
			char name[ 256 ];
			char table[ 256 ];

			// its index, its name and its table's name.
			const std::uint32_t id = bits.read( 16 );
			bits.read_string( name, sizeof( name ) );
			bits.read_string( table, sizeof( table ) );

			const auto found = m_table_index.find( table );

			if( id >= classes || found == m_table_index.end( ) )
				continue;

			m_class_tables[ id ] = found->second;
			m_class_names[ id ]  = name;
		}

		return classes;
	}

	const std::vector< const send_prop_t* >* DemoEntities::flat_props( std::uint32_t server_class ) {
		// is it a class with a table?
		if( server_class >= m_class_tables.size( ) || m_class_tables[ server_class ] >= m_tables.size( ) )
			return nullptr;

		std::vector< const send_prop_t* >& flat = m_flat[ server_class ];

		// put in order once; tables that don't fit together leave none.
		if( !m_flat_built[ server_class ] ) {
			m_flat_built[ server_class ] = true;

			const send_table_t& root = m_tables[ m_class_tables[ server_class ] ];
			flattener_t         flattener{ m_tables, m_table_index, flat };

			if( !flattener.gather( root ) || !flattener.build( root ) )
				flat.clear( );

			sort_by_priority( flat );
		}

		return flat.empty( ) ? nullptr : &flat;
	}
}

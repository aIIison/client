#include "demo_send_props.h"
#include "engine/string_tables.h"

#include "demos/demos.h"

#include <cstdlib>
#include <cstring>
#include <utility>

// the entities each packet changes: their classes' baselines, their changed props, and the walk through a demo.
namespace p2sr::demos {
	namespace {
		// an update names a key by one of this many before it, of which it keeps this many letters.
		constexpr std::size_t history_keys{ 32 };
		constexpr std::size_t history_letters{ 31 };

		std::string read_bytes( message_bits_t& bits, std::uint32_t count ) {
			std::string data( count, '\0' );

			for( char& byte : data )
				byte = static_cast< char >( bits.read( 8 ) );

			return data;
		}

		// a string table entry's key: maybe the start of one before it, then the rest.
		std::string read_key( message_bits_t& bits, const std::vector< std::string >& history ) {
			std::string key;

			if( bits.bit( ) ) {
				const std::uint32_t earlier = bits.read( 5 );
				const std::uint32_t length  = bits.read( 5 );

				if( earlier < history.size( ) )
					key = history[ earlier ].substr( 0, length );
			}

			char rest[ 256 ];
			bits.read_string( rest, sizeof( rest ) );

			return key + rest;
		}
	}

	bool DemoEntities::read_table_frame( const frame_t& frame ) {
		if( frame.m_command == sdk::dem_datatables )
			return read_tables( frame.m_body, frame.m_body_size );

		if( frame.m_command == sdk::dem_stringtables )
			return read_string_tables( frame.m_body, frame.m_body_size );

		return true;
	}

	// -- the classes' baselines --

	bool DemoEntities::read_string_tables( const std::uint8_t* body, std::size_t size ) {
		m_baselines.clear( );
		m_baseline_keys.clear( );

		message_bits_t      bits{ body, size * 8, 0 };
		const std::uint32_t tables = bits.read( 8 );

		for( std::uint32_t table = 0; table < tables && !bits.over( ); ++table ) {
			char name[ 64 ];
			bits.read_string( name, sizeof( name ) );

			// the server's strings, then the client's when it has any.
			read_strings( bits, std::strcmp( name, sdk::INSTANCE_BASELINE_TABLENAME ) == 0 );

			if( bits.bit( ) )
				read_strings( bits, false );
		}

		return !bits.over( );
	}

	void DemoEntities::read_strings( message_bits_t& bits, bool baselines ) {
		const std::uint32_t strings = bits.read( 16 );

		for( std::uint32_t string = 0; string < strings && !bits.over( ); ++string ) {
			char key[ 256 ];
			bits.read_string( key, sizeof( key ) );

			if( baselines )
				m_baseline_keys.emplace_back( key );

			// does it have data?
			if( !bits.bit( ) )
				continue;

			const std::uint32_t length = bits.read( 16 );

			if( baselines )
				keep_baseline( key, read_bytes( bits, length ) );
			else
				bits.skip( static_cast< std::size_t >( length ) * 8 );
		}
	}

	// a baseline's key is its server class's index in decimal; any other isn't kept.
	void DemoEntities::keep_baseline( const char* key, std::string data ) {
		char*               end{ };
		const unsigned long server_class = std::strtoul( key, &end, 10 );

		if( end != key && *end == '\0' )
			m_baselines[ static_cast< std::uint32_t >( server_class ) ] = std::move( data );
	}

	void DemoEntities::take_string_table( const net_message_t& message ) {
		// a new table: is it the baselines'?
		if( message.m_type == sdk::svc_CreateStringTable ) {
			if( std::strcmp( message.m_table_name, sdk::INSTANCE_BASELINE_TABLENAME ) == 0 && !message.m_fixed_size ) {
				m_baseline_table      = m_string_tables;
				m_baseline_entry_bits = floor_log2( message.m_max_entries );
			}

			++m_string_tables;
			return;
		}

		if( message.m_type != sdk::svc_UpdateStringTable )
			return;

		if( static_cast< std::int32_t >( message.m_table ) == m_baseline_table )
			update_baselines( message.m_data, message.m_updated );
	}

	// as engine.dll's own reader (docs/re/coop.md, "A string table's update").
	void DemoEntities::update_baselines( message_bits_t bits, std::uint32_t changes ) {
		// keys from a dictionary aren't used for this table.
		if( bits.bit( ) )
			return;

		std::vector< std::string > history;
		std::int32_t               entry{ -1 };

		for( std::uint32_t changed = 0; changed < changes && !bits.over( ); ++changed ) {
			// the next entry, or one by its index.
			entry = bits.bit( ) ? entry + 1 : static_cast< std::int32_t >( bits.read( m_baseline_entry_bits ) );

			if( !valid( entry ) )
				return;

			const auto at = static_cast< std::size_t >( entry );

			if( at >= m_baseline_keys.size( ) )
				m_baseline_keys.resize( at + 1 );

			// its key, unless it keeps the one it has.
			if( bits.bit( ) )
				m_baseline_keys[ at ] = read_key( bits, history );

			const std::string& key = m_baseline_keys[ at ];

			// its baseline, when that changed.
			if( bits.bit( ) ) {
				const std::uint32_t length = bits.read( 14 );
				keep_baseline( key.c_str( ), read_bytes( bits, length ) );
			}

			// the entries after it can name its key.
			history.push_back( key.substr( 0, history_letters ) );

			if( history.size( ) > history_keys )
				history.erase( history.begin( ) );
		}
	}

	// -- the entities in a packet --

	bool DemoEntities::valid( std::int32_t entity ) noexcept {
		return entity >= 0 && static_cast< std::size_t >( entity ) < sdk::MAX_EDICTS;
	}

	bool DemoEntities::read_entities( const net_message_t& message ) {
		if( m_tables.empty( ) )
			return false;

		message_bits_t bits = message.m_data;
		std::int32_t   entity{ -1 };

		for( std::uint32_t update = 0; update < message.m_updated; ++update ) {
			// which entity is next?
			entity += 1 + static_cast< std::int32_t >( bits.read_index_step( ) );

			if( !valid( entity ) || bits.over( ) )
				return false;

			// it leaves the view, or its props change.
			if( bits.bit( ) )
				read_leave( bits, entity );
			else if( !read_update( bits, entity ) )
				return false;
		}

		return !bits.over( );
	}

	// an entity leaving the view, maybe for good.
	void DemoEntities::read_leave( message_bits_t& bits, std::int32_t entity ) {
		const bool deleted = bits.bit( );

		if( deleted )
			m_entity_classes[ static_cast< std::size_t >( entity ) ] = -1;

		if( m_leave )
			m_leave( m_context, entity, deleted );
	}

	// an entity's changed props, after its class when it comes into view.
	bool DemoEntities::read_update( message_bits_t& bits, std::int32_t entity ) {
		std::int32_t& entity_class = m_entity_classes[ static_cast< std::size_t >( entity ) ];
		const bool    entering     = bits.bit( );

		// its class, then its serial.
		if( entering ) {
			entity_class = static_cast< std::int32_t >( bits.read( m_class_bits ) );
			bits.skip( sdk::NUM_NETWORKED_EHANDLE_SERIAL_NUMBER_BITS );
		}

		if( entity_class < 0 )
			return false;

		const auto server_class = static_cast< std::uint32_t >( entity_class );
		const bool followed     = entity == m_followed || m_followed == every_entity;

		// an entering one starts from its class's baseline.
		if( entering && followed )
			visit_baseline( entity, server_class );

		return read_props( bits, entity, server_class, followed );
	}

	void DemoEntities::visit_baseline( std::int32_t entity, std::uint32_t server_class ) {
		const auto found = m_baselines.find( server_class );

		if( found == m_baselines.end( ) )
			return;

		const std::string& data = found->second;
		message_bits_t     bits{ reinterpret_cast< const std::uint8_t* >( data.data( ) ), data.size( ) * 8, 0 };

		// one that can't be read to its end still gives the props before.
		m_from_baseline = true;
		read_props( bits, entity, server_class, true );
		m_from_baseline = false;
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
			// which prop is next, if any?
			field = read_field( bits, field, new_way );

			if( field < 0 )
				return true;

			if( static_cast< std::size_t >( field ) >= flat->size( ) || bits.over( ) )
				return false;

			// start from zero, but only clear the text's first letter: it is long.
			value.m_integer   = 0;
			value.m_float     = 0.0f;
			value.m_vector    = { };
			value.m_text[ 0 ] = '\0';

			const send_prop_t& prop = *( *flat )[ static_cast< std::size_t >( field ) ];

			if( !read_prop( bits, prop, value ) )
				return false;

			if( followed && m_visit )
				m_visit( m_context, entity, prop, value );
		}
	}

	const char* DemoEntities::entity_class( std::int32_t entity ) const noexcept {
		if( entity < 0 || static_cast< std::size_t >( entity ) >= m_entity_classes.size( ) )
			return nullptr;

		// none is in that index, or one of a class the tables don't have.
		const std::int32_t server_class = m_entity_classes[ static_cast< std::size_t >( entity ) ];

		if( server_class < 0 || static_cast< std::size_t >( server_class ) >= m_class_names.size( ) )
			return nullptr;

		return m_class_names[ static_cast< std::size_t >( server_class ) ].c_str( );
	}

	bool DemoEntities::take_message( const net_message_t& message, std::int32_t& tick ) {
		switch( message.m_type ) {
		case sdk::net_Tick:
			tick = static_cast< std::int32_t >( message.m_tick );
			return true;

		case sdk::svc_CreateStringTable:
		case sdk::svc_UpdateStringTable:
			take_string_table( message );
			return true;

		case sdk::svc_PacketEntities:
			return !tables_read( ) || read_entities( message );

		default:
			return true;
		}
	}

	// -- the walk through a demo --

	namespace {
		struct walking_t {
			DemoEntities& m_entities;
			std::int32_t  m_tick{ -1 };  // the server's, of the last packet
			bool          m_failed{ };
		};

		bool on_walked_message( void* context, const net_message_t& message ) {
			auto& walking = *static_cast< walking_t* >( context );

			walking.m_failed = !walking.m_entities.take_message( message, walking.m_tick );
			return !walking.m_failed;
		}

		bool walk_frame( walking_t& walking, const frame_t& frame, entity_packet_fn_t packet, void* context ) {
			walking.m_failed = !walking.m_entities.read_table_frame( frame );

			// only these hold messages.
			if( frame.m_command != sdk::dem_signon && frame.m_command != sdk::dem_packet )
				return !walking.m_failed;

			// a packet counts even when its entities broke off.
			if( walk_messages( frame.m_body, frame.m_body_size, &on_walked_message, &walking ) )
				packet( context, walking.m_tick );
			else
				walking.m_failed = true;

			return !walking.m_failed;
		}
	}

	bool walk_entity_packets( const std::uint8_t* bytes, std::size_t size, DemoEntities& entities,
	                          entity_packet_fn_t packet, void* context ) {
		sdk::demoheader_t header{ };

		if( !parse_header( bytes, size, header ) )
			return false;

		walking_t  walking{ entities };
		const bool walked = walk_frames( bytes, size, sizeof( sdk::demoheader_t ), false, [ & ]( const frame_t& frame ) {
			return walk_frame( walking, frame, packet, context );
		} );

		return walked && !walking.m_failed;
	}
}

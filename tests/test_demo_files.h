#pragma once

#include "client/user_messages.h"
#include "coordsize.h"
#include "demos/demos.h"
#include "dt_common.h"
#include "engine/protocol.h"
#include "files.h"
#include "game_state.h"
#include "server/edict.h"
#include "server/entity_list.h"
#include "ticks.h"
#include "triggers/triggers.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>
#include <system_error>
#include <vector>

// Portal 2 demo files built byte by byte, for the areas whose tests read demos: the demos' header and positions and a
// watched demo's run (test_demos), board runs replayed from a downloaded demo (test_boards) and a recorded partner's
// pings and taunts (test_demos, test_practice).
namespace p2sr::tests {
	// a demo file's first bytes, as the game writes them.
	inline std::vector< std::uint8_t > demo_bytes( const char* map, std::int32_t ticks ) {
		sdk::demoheader_t header{ };
		std::memcpy( header.demofilestamp, sdk::DEMO_HEADER_ID, sizeof( header.demofilestamp ) );
		header.demoprotocol    = sdk::DEMO_PROTOCOL;
		header.networkprotocol = 2001;

		std::snprintf( header.servername, sizeof( header.servername ), "localhost:27015" );
		std::snprintf( header.clientname, sizeof( header.clientname ), "player" );
		std::snprintf( header.mapname, sizeof( header.mapname ), "%s", map );
		std::snprintf( header.gamedirectory, sizeof( header.gamedirectory ), "portal2" );

		header.playback_time   = static_cast< float >( ticks ) / 60.0f;
		header.playback_ticks  = ticks;
		header.playback_frames = ticks / 2;
		header.signonlength    = 12345;

		const auto* first = reinterpret_cast< const std::uint8_t* >( &header );
		return { first, first + sizeof( header ) };
	}

	// one frame: command, tick, slot.
	inline void add_frame( std::vector< std::uint8_t >& bytes, std::uint8_t command, std::int32_t tick ) {
		bytes.push_back( command );
		const auto* tick_bytes = reinterpret_cast< const std::uint8_t* >( &tick );
		bytes.insert( bytes.end( ), tick_bytes, tick_bytes + sizeof( tick ) );
		bytes.push_back( 0 );
	}

	inline void add_int( std::vector< std::uint8_t >& bytes, std::int32_t value ) {
		const auto* value_bytes = reinterpret_cast< const std::uint8_t* >( &value );
		bytes.insert( bytes.end( ), value_bytes, value_bytes + sizeof( value ) );
	}

	// both split-screen slots' views in a packet.
	inline void add_views( std::vector< std::uint8_t >& bytes, const vector_t& view, const vector_t& second_view ) {
		sdk::democmdinfo_t info{ };
		info.u[ 0 ].viewOrigin = view;
		info.u[ 1 ].viewOrigin = second_view;

		const auto* first = reinterpret_cast< const std::uint8_t* >( &info );
		bytes.insert( bytes.end( ), first, first + sizeof( info ) );
	}

	// a packet or sign-on frame: the views, two sequence numbers, then a body of body_size bytes.
	inline void add_packet( std::vector< std::uint8_t >& bytes, std::uint8_t command, std::int32_t tick,
	                        const vector_t& origin, std::int32_t body_size ) {
		add_frame( bytes, command, tick );
		add_views( bytes, origin, { } );
		add_int( bytes, 1 );
		add_int( bytes, 2 );
		add_int( bytes, body_size );
		bytes.insert( bytes.end( ), static_cast< std::size_t >( body_size ), 0xAB );
	}

	// a message's bits, lowest first, as the game packs them.
	struct bit_writer_t {
		std::vector< std::uint8_t > m_bytes;
		std::size_t                 m_bits{ };

		void put( std::uint32_t value, std::size_t count ) {
			for( std::size_t bit = 0; bit < count; ++bit, ++m_bits ) {
				if( m_bits / 8 >= m_bytes.size( ) )
					m_bytes.push_back( 0 );

				// a field longer than the value is filled with zeros.
				const std::uint32_t one = bit < 32 ? ( value >> bit ) & 1u : 0u;

				std::uint8_t& byte = m_bytes[ m_bits / 8 ];
				byte               = static_cast< std::uint8_t >( byte | one << ( m_bits % 8 ) );
			}
		}

		void put_float( float value ) {
			std::uint32_t bits{ };
			std::memcpy( &bits, &value, sizeof( bits ) );
			put( bits, 32 );
		}

		void put_string( const char* text ) {
			for( ; *text; ++text )
				put( static_cast< std::uint8_t >( *text ), 8 );

			put( 0, 8 );
		}

		// a whole-number world coordinate.
		void put_coord( float value ) {
			const auto whole = static_cast< std::uint32_t >( std::fabs( value ) );
			put( whole != 0 ? 1u : 0u, 1 );
			put( 0, 1 );

			if( whole != 0 ) {
				put( value < 0.0f ? 1u : 0u, 1 );
				put( whole - 1, sdk::COORD_INTEGER_BITS );
			}
		}

		void append( const bit_writer_t& other ) {
			for( std::size_t bit = 0; bit < other.m_bits; ++bit )
				put( other.m_bytes[ bit / 8 ] >> ( bit % 8 ) & 1u, 1 );
		}
	};

	// the sign-on that gives the recording player their slot: in a coop
	// demo, slot 0 of 2 recorded blue and slot 1 orange.
	inline void add_player( std::vector< std::uint8_t >& bytes, std::uint32_t slot, std::uint32_t players ) {
		// a short string message, then the server's info up to the slot and players.
		bit_writer_t writer;
		writer.put( sdk::svc_Print, sdk::NETMSG_TYPE_BITS );
		writer.put( 'H', 8 );
		writer.put( 'i', 8 );
		writer.put( 0, 8 );
		writer.put( sdk::svc_ServerInfo, sdk::NETMSG_TYPE_BITS );
		writer.put( 0, 162 );
		writer.put( slot, 8 );
		writer.put( players, 8 );

		// in a sign-on frame of 64 bytes.
		std::vector< std::uint8_t > message = writer.m_bytes;
		message.resize( 64, 0 );
		add_packet( bytes, sdk::dem_signon, -1, { }, static_cast< std::int32_t >( message.size( ) ) );
		std::copy( message.begin( ), message.end( ), bytes.end( ) - static_cast< std::ptrdiff_t >( message.size( ) ) );
	}

	// a packet that starts with the server's tick.
	inline void add_server_packet( std::vector< std::uint8_t >& bytes, std::int32_t tick, std::uint32_t server_tick,
	                               const vector_t& origin ) {
		add_packet( bytes, sdk::dem_packet, tick, origin, 8 );
		const std::uint64_t message = sdk::net_Tick |
		                              static_cast< std::uint64_t >( server_tick ) << sdk::NETMSG_TYPE_BITS;

		for( std::size_t index = 0; index < 8; ++index )
			bytes[ bytes.size( ) - 8 + index ] = static_cast< std::uint8_t >( message >> ( 8 * index ) );
	}

	// a user command frame whose command has only its number and
	// tick_count: the rest of its fields left out.
	inline void add_tick_command( std::vector< std::uint8_t >& bytes, std::int32_t tick, std::int32_t command_tick ) {
		bit_writer_t body;
		body.put( 1, 1 );
		body.put( static_cast< std::uint32_t >( command_tick ), 32 );
		body.put( 1, 1 );
		body.put( static_cast< std::uint32_t >( command_tick ), 32 );
		body.put( 0, 24 );
		add_frame( bytes, sdk::dem_usercmd, tick );
		add_int( bytes, tick );
		add_int( bytes, static_cast< std::int32_t >( body.m_bytes.size( ) ) );
		bytes.insert( bytes.end( ), body.m_bytes.begin( ), body.m_bytes.end( ) );
	}

	// a packet or sign-on frame holding a message body.
	inline void add_message_frame( std::vector< std::uint8_t >& bytes, std::uint8_t command, std::int32_t tick,
	                               const vector_t& origin, const bit_writer_t& body ) {
		add_packet( bytes, command, tick, origin, static_cast< std::int32_t >( body.m_bytes.size( ) ) );
		std::copy( body.m_bytes.begin( ), body.m_bytes.end( ),
		           bytes.end( ) - static_cast< std::ptrdiff_t >( body.m_bytes.size( ) ) );
	}

	// the server's info for this many players, the recording one in slot, as a sign-on frame.
	inline void add_server_info( std::vector< std::uint8_t >& bytes, std::uint32_t slot, std::uint32_t players = 2 ) {
		bit_writer_t info;
		info.put( sdk::svc_ServerInfo, sdk::NETMSG_TYPE_BITS );
		info.put( 0, 162 );
		info.put( slot, 8 );
		info.put( players, 8 );
		info.put_float( default_interval_per_tick );
		info.put( 'w', 8 );

		for( int text = 0; text < 4; ++text )
			info.put_string( "" );

		add_message_frame( bytes, sdk::dem_signon, -1, { }, info );
	}

	// one networked field of a send table.
	struct send_prop_t {
		std::uint32_t m_type;
		const char*   m_name;
		std::uint32_t m_flags;
		std::uint32_t m_bits;
	};

	inline void add_send_prop( bit_writer_t& tables, const send_prop_t& prop ) {
		tables.put( prop.m_type, 5 );
		tables.put_string( prop.m_name );
		tables.put( prop.m_flags, sdk::SPROP_NUMFLAGBITS_NETWORKED );
		tables.put( sdk::SENDPROP_DEFAULT_PRIORITY, 8 );
		tables.put_float( 0.0f );
		tables.put_float( 1.0f );
		tables.put( prop.m_bits, 7 );
	}

	// a send table's start: its name and how many fields follow.
	inline void begin_send_table( bit_writer_t& tables, const char* name, std::uint32_t fields ) {
		tables.put( 1, 1 );
		tables.put( 0, 1 );
		tables.put_string( name );
		tables.put( fields, 10 );
	}

	// the world's table, then the player's name and field count; its fields follow.
	inline void begin_send_tables( bit_writer_t& tables, std::uint32_t player_fields ) {
		begin_send_table( tables, "DT_World", 1 );
		add_send_prop( tables, { sdk::DPT_Int, "m_nWorld", sdk::SPROP_UNSIGNED, 4 } );
		begin_send_table( tables, "DT_Portal_Player", player_fields );
	}

	// the two classes that use the tables, then the whole as a data tables frame.
	inline void end_send_tables( std::vector< std::uint8_t >& bytes, bit_writer_t& tables ) {
		tables.put( 0, 1 );
		tables.put( 2, 16 );
		tables.put( 0, 16 );
		tables.put_string( "CWorld" );
		tables.put_string( "DT_World" );
		tables.put( 1, 16 );
		tables.put_string( "CPortal_Player" );
		tables.put_string( "DT_Portal_Player" );
		add_frame( bytes, sdk::dem_datatables, 0 );
		add_int( bytes, static_cast< std::int32_t >( tables.m_bytes.size( ) ) );
		bytes.insert( bytes.end( ), tables.m_bytes.begin( ), tables.m_bytes.end( ) );
	}

	// a coop demo's start (docs/re/coop.md): the server's info for two players, the recording player in slot, then the
	// send tables of a world and a player whose taunt, conditions and challenge mode timer the server sends.
	inline void add_coop_start( std::vector< std::uint8_t >& bytes, std::uint32_t slot ) {
		add_server_info( bytes, slot );

		bit_writer_t tables;
		begin_send_tables( tables, 4 );
		add_send_prop( tables, { sdk::DPT_Float, "m_flOther", 0, 8 } );
		add_send_prop( tables, { sdk::DPT_Int, "m_nPlayerCond", sdk::SPROP_UNSIGNED, 4 } );
		add_send_prop( tables, { sdk::DPT_String, "m_szTauntForce", 0, 0 } );
		add_send_prop( tables, { sdk::DPT_Float, "fNumSecondsTaken", sdk::SPROP_NOSCALE, 0 } );
		end_send_tables( bytes, tables );
	}

	// a coop packet on a server tick: maybe a ping everyone was sent (from player, delay seconds before it shows),
	// then maybe the first player (entity 1) entering with its challenge mode timer, and maybe the player's entity (2)
	// entering or changing its conditions and taunt.
	struct coop_packet_t {
		std::int32_t  m_tick;
		std::uint32_t m_server_tick;
		vector_t      m_origin;
		const char*   m_ping;  // its name; null for none
		std::uint32_t m_pinger;
		float         m_delay;
		vector_t      m_ping_at;
		bool          m_enters;
		std::int32_t  m_conditions;        // -1 unchanged
		const char*   m_taunt;             // null unchanged
		float         m_seconds{ -1.0f };  // the first player (entity 1) entering with its timer at this; -1 none
	};

	// a field's index after the last one, the new way of numbering them.
	inline void add_field_index( bit_writer_t& entity, std::int32_t& last, std::int32_t index ) {
		if( index == last + 1 )
			entity.put( 1, 1 );

		else {
			entity.put( 0, 1 );
			entity.put( 1, 1 );
			entity.put( static_cast< std::uint32_t >( index - last - 1 ), 3 );
		}

		last = index;
	}

	// an entity entering as a player (class 1).
	inline void add_player_class( bit_writer_t& entity ) {
		entity.put( 1, 2 );
		entity.put( 0, 10 );
	}

	inline void add_coop_packet( std::vector< std::uint8_t >& bytes, const coop_packet_t& packet ) {
		// the server's tick.
		bit_writer_t body;
		body.put( sdk::net_Tick, sdk::NETMSG_TYPE_BITS );
		body.put( packet.m_server_tick, 32 );
		body.put( 0, 32 );

		// the ping, as a locator message.
		if( packet.m_ping ) {
			bit_writer_t locator;
			locator.put( packet.m_pinger, 16 );
			locator.put( sdk::INVALID_NETWORKED_EHANDLE_VALUE, 32 );
			locator.put_float( static_cast< float >( packet.m_server_tick ) / 60.0f + packet.m_delay );
			locator.put( 1, 1 );
			locator.put( 1, 1 );
			locator.put( 1, 1 );
			locator.put_coord( packet.m_ping_at.m_x );
			locator.put_coord( packet.m_ping_at.m_y );
			locator.put_coord( packet.m_ping_at.m_z );
			locator.put( 0, 3 );  // the normal: straight up
			locator.put_string( packet.m_ping );
			body.put( sdk::svc_UserMessage, sdk::NETMSG_TYPE_BITS );
			body.put( sdk::AddLocator, 8 );
			body.put( static_cast< std::uint32_t >( locator.m_bits ), 12 );
			body.append( locator );
		}

		// the changed entities, in entity order.
		bit_writer_t  entities;
		std::uint32_t updated{ };
		std::int32_t  previous{ -1 };

		if( packet.m_seconds >= 0.0f ) {
			entities.put( 1, 6 );  // entity 1
			entities.put( 0, 1 );
			entities.put( 1, 1 );
			add_player_class( entities );
			entities.put( 1, 1 );
			std::int32_t last{ -1 };
			add_field_index( entities, last, 3 );
			entities.put_float( packet.m_seconds );
			entities.put( 0, 2 );
			entities.put( 127, 7 );
			entities.put( 127, 7 );
			previous = 1;
			++updated;
		}

		if( packet.m_enters || packet.m_conditions >= 0 || packet.m_taunt ) {
			bit_writer_t& entity = entities;
			entity.put( static_cast< std::uint32_t >( 2 - previous - 1 ), 6 );  // entity 2
			entity.put( 0, 1 );
			entity.put( packet.m_enters ? 1u : 0u, 1 );

			if( packet.m_enters )
				add_player_class( entity );

			entity.put( 1, 1 );  // the new way of numbering fields
			std::int32_t last{ -1 };

			if( packet.m_enters ) {
				add_field_index( entity, last, 0 );
				entity.put( 200, 8 );
			}

			if( packet.m_conditions >= 0 ) {
				add_field_index( entity, last, 1 );
				entity.put( static_cast< std::uint32_t >( packet.m_conditions ), 4 );
			}

			if( packet.m_taunt ) {
				add_field_index( entity, last, 2 );
				entity.put( static_cast< std::uint32_t >( std::strlen( packet.m_taunt ) ), sdk::DT_MAX_STRING_BITS );

				for( const char* letter = packet.m_taunt; *letter; ++letter )
					entity.put( static_cast< std::uint8_t >( *letter ), 8 );
			}

			entity.put( 0, 2 );
			entity.put( 127, 7 );
			entity.put( 127, 7 );
			++updated;
		}

		// the entity message around them.
		if( updated > 0 ) {
			body.put( sdk::svc_PacketEntities, sdk::NETMSG_TYPE_BITS );
			body.put( 0, sdk::MAX_EDICT_BITS );
			body.put( 0, 2 );
			body.put( updated, sdk::MAX_EDICT_BITS );
			body.put( static_cast< std::uint32_t >( entities.m_bits ), sdk::DELTASIZE_BITS );
			body.put( 0, 1 );
			body.append( entities );
		}

		add_message_frame( bytes, sdk::dem_packet, packet.m_tick, packet.m_origin, body );
	}

	// a demo whose player walks 10 units along x per tick from the
	// origin (the feet), on the floor, for 30 ticks.
	inline std::string walking_demo( const char* map ) {
		std::vector< std::uint8_t > bytes = demo_bytes( map, 30 );

		for( std::int32_t tick = 0; tick < 30; ++tick )
			add_packet( bytes, sdk::dem_packet, tick, { static_cast< float >( tick ) * 10.0f, 0.0f, 0.0f }, 0 );

		add_frame( bytes, sdk::dem_stop, 30 );
		return std::string( bytes.begin( ), bytes.end( ) );
	}

	// the player's own split set for a map: a load start, then zones at x 100 and 200.
	inline bool write_walk_set( const char* user_data, const char* map ) {
		const std::string text =
		    std::string{ R"({ "version": 1, "name": "Walk", "maps": [ ")" } + map +
		    R"(" ], "rules": [ { "name": "Start", "kind": "load", "action": "force_start" },)"
		    R"( { "name": "Door", "kind": "zone", "center": [ 100, 0, 0 ], "size": [ 20, 200, 64 ], "angle": 0 },)"
		    R"( { "name": "Exit", "kind": "zone", "center": [ 200, 0, 0 ], "size": [ 20, 200, 64 ], "angle": 0 } ] })";
		const std::string path = triggers::user_path( user_data, map );
		std::error_code   error;
		std::filesystem::create_directories( std::filesystem::u8path( path ).parent_path( ), error );

		return write_file( path, text );
	}

	// a coop demo's start for the robot tracks: the server's info for two players, the recording player in slot, then
	// the send tables of a world and a player whose origin, eye angles and flags the server sends (fields 0 to 3).
	inline void add_robot_start( std::vector< std::uint8_t >& bytes, std::uint32_t slot ) {
		add_server_info( bytes, slot );

		bit_writer_t tables;
		begin_send_tables( tables, 4 );
		add_send_prop( tables, { sdk::DPT_Vector, "m_vecOrigin", sdk::SPROP_NOSCALE, 0 } );
		add_send_prop( tables, { sdk::DPT_Float, "m_angEyeAngles[0]", sdk::SPROP_NOSCALE, 0 } );
		add_send_prop( tables, { sdk::DPT_Float, "m_angEyeAngles[1]", sdk::SPROP_NOSCALE, 0 } );
		add_send_prop( tables, { sdk::DPT_Int, "m_fFlags", sdk::SPROP_UNSIGNED, 10 } );
		end_send_tables( bytes, tables );
	}

	// one player entity's change in a robot packet: entering or changing
	// its origin, eye angles and flags, or leaving the view.
	struct robot_entity_t {
		std::int32_t m_entity;  // 1 (blue) or 2 (orange)
		bool         m_enters;
		bool         m_leaves;
		vector_t     m_origin;
		float        m_pitch;
		float        m_yaw;
		std::int32_t m_flags;
	};

	// a packet on a server tick with both split-screen slots' views and the players' changes, in entity order.
	inline void add_robot_packet( std::vector< std::uint8_t >& bytes, std::int32_t tick, std::uint32_t server_tick,
	                              const vector_t& view, const vector_t& second_view,
	                              const std::vector< robot_entity_t >& players ) {
		// the server's tick.
		bit_writer_t body;
		body.put( sdk::net_Tick, sdk::NETMSG_TYPE_BITS );
		body.put( server_tick, 32 );
		body.put( 0, 32 );
		bit_writer_t entities;
		std::int32_t previous{ -1 };

		// each player's change.
		for( const robot_entity_t& player : players ) {
			entities.put( static_cast< std::uint32_t >( player.m_entity - previous - 1 ), 6 );
			previous = player.m_entity;

			if( player.m_leaves ) {
				entities.put( 1, 1 );
				entities.put( 0, 1 );  // not deleted
				continue;
			}

			entities.put( 0, 1 );
			entities.put( player.m_enters ? 1u : 0u, 1 );

			if( player.m_enters ) {
				entities.put( 1, 2 );  // class 1, the player
				entities.put( 0, 10 );
			}

			entities.put( 1, 1 );  // the new way of numbering fields: 0, 1, 2, 3 in turn
			entities.put( 1, 1 );
			entities.put_float( player.m_origin.m_x );
			entities.put_float( player.m_origin.m_y );
			entities.put_float( player.m_origin.m_z );
			entities.put( 1, 1 );
			entities.put_float( player.m_pitch );
			entities.put( 1, 1 );
			entities.put_float( player.m_yaw );
			entities.put( 1, 1 );
			entities.put( static_cast< std::uint32_t >( player.m_flags ), 10 );
			entities.put( 0, 2 );
			entities.put( 127, 7 );
			entities.put( 127, 7 );
		}

		// the entity message around them.
		if( !players.empty( ) ) {
			body.put( sdk::svc_PacketEntities, sdk::NETMSG_TYPE_BITS );
			body.put( 0, sdk::MAX_EDICT_BITS );
			body.put( 0, 2 );
			body.put( static_cast< std::uint32_t >( players.size( ) ), sdk::MAX_EDICT_BITS );
			body.put( static_cast< std::uint32_t >( entities.m_bits ), sdk::DELTASIZE_BITS );
			body.put( 0, 1 );
			body.append( entities );
		}

		// the packet frame, with a view origin for each slot.
		add_frame( bytes, sdk::dem_packet, tick );
		add_views( bytes, view, second_view );
		add_int( bytes, 1 );
		add_int( bytes, 2 );
		add_int( bytes, static_cast< std::int32_t >( body.m_bytes.size( ) ) );
		bytes.insert( bytes.end( ), body.m_bytes.begin( ), body.m_bytes.end( ) );
	}

	// a user command of a split-screen slot with its number and tick_count
	// only.
	inline void add_slot_command( std::vector< std::uint8_t >& bytes, std::int32_t tick, std::uint8_t slot,
	                              std::int32_t command_tick ) {
		const std::size_t frame = bytes.size( );
		add_tick_command( bytes, tick, command_tick );
		bytes[ frame + 1 + sizeof( tick ) ] = slot;  // after the command byte and the tick
	}

	// a coop demo of ten ticks as robot's player (0 blue, 1 orange), its commands from the server's tick after start.
	inline std::string robot_demo( std::uint32_t slot, std::int32_t start, const char* map ) {
		auto demo = demo_bytes( map, 10 );
		add_coop_start( demo, slot );
		for( int tick = 1; tick <= 10; ++tick ) {
			add_tick_command( demo, tick, start + tick );
			coop_packet_t packet{ };
			packet.m_tick        = tick;
			packet.m_server_tick = static_cast< std::uint32_t >( start + tick );
			packet.m_conditions  = -1;
			add_coop_packet( demo, packet );
		}

		add_frame( demo, sdk::dem_stop, 10 );
		return { demo.begin( ), demo.end( ) };
	}
}

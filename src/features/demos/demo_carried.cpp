#include "demo_carried.h"

#include "demo_entities.h"
#include "demo_messages.h"
#include "demo_reader.h"
#include "demos.h"
#include "text.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <memory>

namespace p2sr::demos {
	namespace {
		constexpr std::size_t max_entities{ 2048 };
		// players are the entities after the world: 1 and 2 in coop.
		constexpr std::int32_t players{ 2 };
		// what of a cell-coded origin a packet has sent: its cell bits, the
		// three cells and the offset in them.
		constexpr std::uint8_t known_bits{ 1u << 0 };
		constexpr std::uint8_t known_cells{ 7u << 1 };
		constexpr std::uint8_t known_offset{ 1u << 4 };
		constexpr std::uint8_t known_cell_origin{ known_bits | known_cells | known_offset };

		// the networked values of one entity this reader needs.
		struct entity_state_t {
			std::int64_t m_cell_bits;
			std::int64_t m_cells[ 3 ];
			vector_t     m_origin;  // the offset in its cell when cell-coded
			vector_t     m_angles;
			std::uint8_t m_known;
			bool         m_cell_coded;
			bool         m_moved;   // in this packet
			bool         m_asleep;  // went to sleep in this packet
			std::int64_t m_attached;
			bool         m_attached_changed;
		};

		struct reading_t {
			DemoEntities                               m_entities;
			std::array< entity_state_t, max_entities > m_states{ };
			std::int32_t                               m_player{ -1 };  // the recording player's entity
			std::int32_t                               m_tick{ -1 };
			bool                                       m_failed{ };
			std::vector< carried_t >*                  m_carried{ };
			std::int32_t                               m_held{ -1 };  // the carried object in hand
			std::vector< std::size_t >                 m_settling;    // dropped, still moving
		};

		void on_prop( void* context, std::int32_t entity, const send_prop_t& prop, const prop_value_t& value ) {
			if( entity < 0 || static_cast< std::size_t >( entity ) >= max_entities )
				return;

			auto&           reading = *static_cast< reading_t* >( context );
			entity_state_t& state   = reading.m_states[ static_cast< std::size_t >( entity ) ];
			const char*     name    = prop.m_name.c_str( );
			if( entity <= players ) {
				if( std::strcmp( name, "m_hAttachedObject" ) == 0 ) {
					state.m_attached         = value.m_integer;
					state.m_attached_changed = true;
				}
				return;
			}

			if( std::strcmp( name, "m_vecOrigin" ) == 0 ) {
				state.m_origin     = value.m_vector;
				state.m_cell_coded = cell_coded( prop );
				state.m_known |= known_offset;
				state.m_moved = true;
			} else if( std::strcmp( name, "m_angRotation" ) == 0 ) {
				state.m_angles = value.m_vector;
				state.m_moved  = true;
			} else if( std::strcmp( name, "m_cellbits" ) == 0 ) {
				state.m_cell_bits = value.m_integer;
				state.m_known |= known_bits;
			} else if( std::strncmp( name, "m_cell", 6 ) == 0 && name[ 6 ] >= 'X' && name[ 6 ] <= 'Z' && name[ 7 ] == '\0' ) {
				const int axis        = name[ 6 ] - 'X';
				state.m_cells[ axis ] = value.m_integer;
				state.m_known |= static_cast< std::uint8_t >( 1u << ( 1 + axis ) );
				state.m_moved = true;
			} else if( std::strcmp( name, "m_bAwake" ) == 0 )
				state.m_asleep = value.m_integer == 0;
		}

		bool on_message( void* context, const net_message_t& message ) {
			auto& reading = *static_cast< reading_t* >( context );
			switch( message.m_type ) {
			case net_tick:
				reading.m_tick = static_cast< std::int32_t >( message.m_tick );
				break;
			case net_server_info:
				if( message.m_players == 2 && message.m_slot < 2 )
					reading.m_player = static_cast< std::int32_t >( message.m_slot ) + 1;
				break;
			case net_packet_entities:
				if( reading.m_player > 0 && reading.m_entities.has_tables( ) && !reading.m_entities.read_entities( message ) ) {
					reading.m_failed = true;
					return false;
				}
				break;
			default:
				break;
			}
			return true;
		}

		// where an entity is, when every part of its origin has been sent.
		bool position_of( const entity_state_t& state, vector_t& position ) noexcept {
			if( !state.m_cell_coded ) {
				position = state.m_origin;
				return ( state.m_known & known_offset ) != 0;
			}
			if( ( state.m_known & known_cell_origin ) != known_cell_origin )
				return false;

			position = { cell_coordinate( state.m_cells[ 0 ], state.m_cell_bits, state.m_origin.m_x ), cell_coordinate( state.m_cells[ 1 ], state.m_cell_bits, state.m_origin.m_y ),
			             cell_coordinate( state.m_cells[ 2 ], state.m_cell_bits, state.m_origin.m_z ) };
			return true;
		}

		// a point of the carried object's path at this packet; one per tick.
		void add_point( reading_t& reading, carried_t& carried ) {
			const entity_state_t& state = reading.m_states[ static_cast< std::size_t >( carried.m_entity ) ];
			demo_moment_t         point{ };
			if( !position_of( state, point.m_position ) )
				return;
			point.m_tick         = reading.m_tick;
			point.m_command_tick = reading.m_tick;
			point.m_angles       = state.m_angles;
			if( !carried.m_path.empty( ) && carried.m_path.back( ).m_tick >= point.m_tick )
				carried.m_path.back( ) = point;
			else
				carried.m_path.push_back( point );
		}

		void settle( reading_t& reading, std::size_t index ) {
			reading.m_settling.erase( std::remove( reading.m_settling.begin( ), reading.m_settling.end( ), index ), reading.m_settling.end( ) );
			( *reading.m_carried )[ index ].m_rest = reading.m_tick;
		}

		// a dropped object stops being followed once another player takes it.
		void taken( reading_t& reading, std::int32_t entity ) {
			for( std::size_t at = reading.m_settling.size( ); at-- > 0; ) {
				const std::size_t index = reading.m_settling[ at ];
				if( ( *reading.m_carried )[ index ].m_entity == entity )
					settle( reading, index );
			}
		}

		// after a packet: who took or let go of what, and where it went.
		void take_packet( reading_t& reading ) {
			if( reading.m_tick < 0 || reading.m_player <= 0 )
				return;

			std::vector< carried_t >& carried = *reading.m_carried;
			for( std::int32_t player = 1; player <= players; ++player ) {
				entity_state_t& state = reading.m_states[ static_cast< std::size_t >( player ) ];
				if( !state.m_attached_changed )
					continue;
				state.m_attached_changed = false;
				const std::int32_t entity =
				    static_cast< std::uint64_t >( state.m_attached ) == no_handle ? -1 : static_cast< std::int32_t >( static_cast< std::uint64_t >( state.m_attached ) & handle_index_mask );
				if( player != reading.m_player ) {
					if( entity > players )
						taken( reading, entity );
					continue;
				}

				const std::int32_t held = reading.m_held >= 0 ? carried[ static_cast< std::size_t >( reading.m_held ) ].m_entity : -1;
				if( entity == held )
					continue;
				if( reading.m_held >= 0 ) {
					carried[ static_cast< std::size_t >( reading.m_held ) ].m_dropped = reading.m_tick;
					reading.m_settling.push_back( static_cast< std::size_t >( reading.m_held ) );
					reading.m_held = -1;
				}
				if( entity <= players || static_cast< std::size_t >( entity ) >= max_entities )
					continue;
				taken( reading, entity );
				carried_t   picked{ };
				const char* class_name = reading.m_entities.entity_class( entity );
				picked.m_entity        = entity;
				copy_text( picked.m_class, sizeof( picked.m_class ), class_name ? class_name : "" );
				picked.m_picked = picked.m_held = reading.m_tick;
				picked.m_dropped = picked.m_rest = -1;
				reading.m_held                   = static_cast< std::int32_t >( carried.size( ) );
				carried.push_back( std::move( picked ) );
				add_point( reading, carried.back( ) );
			}

			if( reading.m_held >= 0 ) {
				carried_t&            in_hand = carried[ static_cast< std::size_t >( reading.m_held ) ];
				const entity_state_t& state   = reading.m_states[ static_cast< std::size_t >( in_hand.m_entity ) ];
				in_hand.m_held                = reading.m_tick;
				if( state.m_moved )
					add_point( reading, in_hand );
			}
			for( std::size_t at = reading.m_settling.size( ); at-- > 0; ) {
				const std::size_t     index   = reading.m_settling[ at ];
				carried_t&            dropped = carried[ index ];
				const entity_state_t& state   = reading.m_states[ static_cast< std::size_t >( dropped.m_entity ) ];
				const char*           now     = reading.m_entities.entity_class( dropped.m_entity );
				if( !now || std::strcmp( now, dropped.m_class ) != 0 ) {
					settle( reading, index );
					continue;
				}
				if( state.m_moved )
					add_point( reading, dropped );
				if( state.m_asleep || reading.m_tick - dropped.m_dropped >= longest_settle )
					settle( reading, index );
			}
			for( entity_state_t& state : reading.m_states )
				state.m_moved = state.m_asleep = false;
		}
	}

	float cell_coordinate( std::int64_t cell, std::int64_t cell_bits, float offset ) noexcept {
		return static_cast< float >( cell * ( std::int64_t{ 1 } << ( cell_bits & 31 ) ) ) - cell_origin + offset;
	}

	bool read_carried( const std::uint8_t* bytes, std::size_t size, std::vector< carried_t >& carried ) {
		carried.clear( );
		auto reading       = std::make_unique< reading_t >( );
		reading->m_carried = &carried;
		reading->m_entities.follow( every_entity, &on_prop, reading.get( ) );
		for( entity_state_t& state : reading->m_states )
			state.m_attached = static_cast< std::int64_t >( no_handle );

		demo_header_t header{ };
		const bool    walked = parse_header( bytes, size, header ) && walk_frames( bytes, size, header_size, false, [ & ]( const frame_t& frame ) {
                                if( frame.m_command == command_data_tables ) {
                                    if( !reading->m_entities.read_tables( frame.m_body, frame.m_body_size ) )
                                        reading->m_failed = true;
                                } else if( frame.m_command == command_string_table ) {
                                    if( !reading->m_entities.read_string_tables( frame.m_body, frame.m_body_size ) )
                                        reading->m_failed = true;
                                } else if( frame.m_command == command_signon || frame.m_command == command_packet ) {
                                    if( !walk_messages( frame.m_body, frame.m_body_size, &on_message, reading.get( ) ) )
                                        reading->m_failed = true;
                                    take_packet( *reading );
                                }
                                return !reading->m_failed;
                            } );
		if( !walked || reading->m_failed || reading->m_player < 0 ) {
			carried.clear( );
			return false;
		}

		// what the demo's end cut short ends there.
		for( carried_t& one : carried ) {
			if( one.m_rest < 0 )
				one.m_rest = reading->m_tick;
		}
		return true;
	}
}

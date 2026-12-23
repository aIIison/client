#include "demo_carried.h"

#include "demo_entities.h"
#include "demo_messages.h"
#include "demo_reader.h"
#include "demos/demos.h"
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
		// the networked values of one entity this reader needs.
		// a place an object moved to, in a packet.
		struct recent_t {
			std::int32_t m_tick{ -1 };
			vector_t     m_position;
		};
		// enough of a guest's packets for catch_window.
		constexpr std::size_t recent_places{ 32 };

		struct entity_state_t {
			const char*  m_class;  // the server class last in this index; null for none
			bool         m_seen;   // it sent props of its own: its class's baseline is stale
			vector_t     m_angles;
			bool         m_moved;     // in this packet
			bool         m_asleep;    // went to sleep in this packet
			std::int32_t m_attached;  // a player's m_hAttachedObject; -1 for none
			std::int32_t m_was_attached;
			bool         m_attached_changed;
			char         m_name[ 64 ];  // m_iName
			std::int32_t m_last_moved;  // the tick of the last packet before this one that moved it; -1 none
			// its places in the last packets that moved it, a ring (carried_t::m_coming)
			std::array< recent_t, recent_places > m_recent;
			std::uint8_t                          m_recent_next;
		};

		struct reading_t {
			DemoEntities                               m_entities;
			EntityPlaces                               m_places;
			std::array< entity_state_t, max_entities > m_states{ };
			std::int32_t                               m_player{ -1 };  // the recording player's entity
			std::int32_t                               m_tick{ -1 };
			bool                                       m_failed{ };
			std::vector< carried_t >*                  m_carried{ };
			std::vector< taken_t >*                    m_others{ };
			std::vector< object_place_t >*             m_objects{ };
			std::int32_t                               m_held{ -1 };  // the carried object in hand
			std::vector< std::size_t >                 m_settling;    // dropped, still moving
		};

		void object_event( reading_t& reading, std::int32_t entity, object_event_t event,
		                   const vector_t& position = { }, const vector_t& angles = { } ) {
			constexpr const char* classes[]{ "CPropWeightedCube", "CPropMonsterBox", "CPropGlassFutbol",
			                                 "CPropExplodingFutbol" };

			if( !reading.m_objects || entity <= players || static_cast< std::size_t >( entity ) >= max_entities )
				return;

			const char* class_name = reading.m_states[ static_cast< std::size_t >( entity ) ].m_class;

			if( !class_name ||
			    std::none_of( std::begin( classes ), std::end( classes ),
			                  [ class_name ]( const char* one ) { return std::strcmp( one, class_name ) == 0; } ) )
				return;

			object_place_t object{ entity, event, {} };
			object.m_place.m_tick = object.m_place.m_command_tick = reading.m_tick;
			object.m_place.m_position                             = position;
			object.m_place.m_angles                               = angles;
			reading.m_objects->push_back( object );
		}

		void on_prop( void* context, std::int32_t entity, const send_prop_t& prop, const prop_value_t& value ) {
			if( entity < 0 || static_cast< std::size_t >( entity ) >= max_entities )
				return;

			auto&           reading = *static_cast< reading_t* >( context );
			entity_state_t& state   = reading.m_states[ static_cast< std::size_t >( entity ) ];
			// another entity in the same index starts afresh.
			const char* class_name = reading.m_entities.entity_class( entity );

			if( state.m_class != class_name ) {
				state.m_class = class_name;
				state.m_seen  = false;
				reading.m_places.forget( entity );
			}

			// one that comes back into view keeps what it had (docs/re/coop.md).
			if( !reading.m_entities.from_baseline( ) )
				state.m_seen = true;
			else if( state.m_seen )
				return;

			const char* name = prop.m_name.c_str( );

			if( entity <= players ) {
				if( std::strcmp( name, "m_hAttachedObject" ) == 0 ) {
					state.m_attached         = handle_index( value );
					state.m_attached_changed = true;
				}

				return;
			}

			if( std::strcmp( name, "m_angRotation" ) == 0 )
				state.m_angles = value.m_vector;

			if( reading.m_places.take( entity, prop, value ) ) {
				// the cell bits alone don't move it.
				state.m_moved = state.m_moved || std::strcmp( name, "m_cellbits" ) != 0;
			} else if( std::strcmp( name, "m_bAwake" ) == 0 )
				state.m_asleep = value.m_integer == 0;
			else if( std::strcmp( name, "m_iName" ) == 0 )
				copy_text( state.m_name, sizeof( state.m_name ), value.m_text );
		}

		void on_leave( void* context, std::int32_t entity, bool deleted ) {
			auto& reading = *static_cast< reading_t* >( context );

			if( !deleted || entity < 0 || static_cast< std::size_t >( entity ) >= max_entities )
				return;

			object_event( reading, entity, object_event_t::gone );
			reading.m_states[ static_cast< std::size_t >( entity ) ].m_class = nullptr;
			reading.m_places.forget( entity );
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

			case net_create_string_table:
			case net_update_string_table:
				reading.m_entities.take_string_table( message );
				break;
			case net_packet_entities:
				if( reading.m_player > 0 && reading.m_entities.has_tables( ) &&
				    !reading.m_entities.read_entities( message ) ) {
					reading.m_failed = true;
					return false;
				}

				break;

			default:
				break;
			}

			return true;
		}

		// a point of the carried object's path at this packet; one per tick.
		void add_point( reading_t& reading, carried_t& carried ) {
			const entity_state_t& state = reading.m_states[ static_cast< std::size_t >( carried.m_entity ) ];
			demo_moment_t         point{ };

			if( !reading.m_places.position( carried.m_entity, point.m_position ) )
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
			reading.m_settling.erase( std::remove( reading.m_settling.begin( ), reading.m_settling.end( ), index ),
			                          reading.m_settling.end( ) );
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

		// an object picked up at tick still moving in the packets before it:
		// its places since it kept moving, within catch_window.
		void coming( const entity_state_t& state, std::int32_t tick, std::vector< demo_moment_t >& places ) {
			places.clear( );

			std::int32_t later = tick;

			for( std::size_t back = 1; back <= recent_places; ++back ) {
				const recent_t& one = state.m_recent[ ( state.m_recent_next + recent_places - back ) % recent_places ];

				if( one.m_tick < 0 || later - one.m_tick > catch_gap || tick - one.m_tick > catch_window )
					break;

				demo_moment_t place{ };
				place.m_tick         = one.m_tick;
				place.m_command_tick = one.m_tick;
				place.m_position     = one.m_position;
				places.push_back( place );
				later = one.m_tick;
			}

			std::reverse( places.begin( ), places.end( ) );
		}

		// the other player took an entity or let go of theirs.
		void take_others( reading_t& reading, std::int32_t entity ) {
			if( reading.m_others && !reading.m_others->empty( ) && reading.m_others->back( ).m_dropped < 0 )
				reading.m_others->back( ).m_dropped = reading.m_tick;

			if( entity <= players || static_cast< std::size_t >( entity ) >= max_entities )
				return;

			taken( reading, entity );

			if( !reading.m_others )
				return;

			taken_t     other{ };
			const char* class_name = reading.m_entities.entity_class( entity );

			other.m_entity  = entity;
			other.m_tick    = reading.m_tick;
			other.m_dropped = -1;
			copy_text( other.m_class, sizeof( other.m_class ), class_name ? class_name : "" );
			copy_text( other.m_name, sizeof( other.m_name ),
			           reading.m_states[ static_cast< std::size_t >( entity ) ].m_name );
			reading.m_others->push_back( other );
		}

		// the player's hands hold another entity than before, or none.
		void take_own( reading_t& reading, std::int32_t entity ) {
			std::vector< carried_t >& carried = *reading.m_carried;
			const std::int32_t        held =
                reading.m_held >= 0 ? carried[ static_cast< std::size_t >( reading.m_held ) ].m_entity : -1;

			if( entity == held )
				return;

			if( reading.m_held >= 0 ) {
				carried[ static_cast< std::size_t >( reading.m_held ) ].m_dropped = reading.m_tick;
				reading.m_settling.push_back( static_cast< std::size_t >( reading.m_held ) );
				reading.m_held = -1;
			}

			if( entity <= players || static_cast< std::size_t >( entity ) >= max_entities )
				return;

			taken( reading, entity );

			const entity_state_t& state = reading.m_states[ static_cast< std::size_t >( entity ) ];
			carried_t             picked{ };
			const char*           class_name = reading.m_entities.entity_class( entity );

			picked.m_entity = entity;
			copy_text( picked.m_class, sizeof( picked.m_class ), class_name ? class_name : "" );
			picked.m_picked = picked.m_held = reading.m_tick;
			picked.m_dropped = picked.m_rest = -1;
			picked.m_moved                   = state.m_last_moved;
			copy_text( picked.m_name, sizeof( picked.m_name ), state.m_name );
			coming( state, reading.m_tick, picked.m_coming );
			reading.m_held = static_cast< std::int32_t >( carried.size( ) );
			carried.push_back( std::move( picked ) );
			add_point( reading, carried.back( ) );
		}

		// the path of what is in hand, and of what was dropped until it rests.
		void follow_paths( reading_t& reading ) {
			std::vector< carried_t >& carried = *reading.m_carried;

			if( reading.m_held >= 0 ) {
				carried_t&            in_hand = carried[ static_cast< std::size_t >( reading.m_held ) ];
				const entity_state_t& state   = reading.m_states[ static_cast< std::size_t >( in_hand.m_entity ) ];

				in_hand.m_held = reading.m_tick;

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
		}

		// each entity's last places, for the way it came by when it is taken.
		void keep_places( reading_t& reading ) {
			for( std::size_t entity = 0; entity < max_entities; ++entity ) {
				entity_state_t& state = reading.m_states[ entity ];
				vector_t        at{ };

				if( state.m_moved && reading.m_places.position( static_cast< std::int32_t >( entity ), at ) ) {
					state.m_recent[ state.m_recent_next ] = { reading.m_tick, at };
					state.m_recent_next = static_cast< std::uint8_t >( ( state.m_recent_next + 1 ) % recent_places );
					object_event( reading, static_cast< std::int32_t >( entity ), object_event_t::moved, at,
					              state.m_angles );
				}

				if( state.m_moved )
					state.m_last_moved = reading.m_tick;

				state.m_moved = state.m_asleep = false;
			}
		}

		// after a packet: who took or let go of what, and where it went.
		void take_packet( reading_t& reading ) {
			if( reading.m_tick < 0 || reading.m_player <= 0 )
				return;

			for( std::int32_t player = 1; player <= players; ++player ) {
				entity_state_t& state = reading.m_states[ static_cast< std::size_t >( player ) ];

				if( !state.m_attached_changed )
					continue;

				state.m_attached_changed = false;

				const std::int32_t entity = state.m_attached;

				if( state.m_was_attached != entity ) {
					object_event( reading, state.m_was_attached, object_event_t::dropped );
					object_event( reading, entity, object_event_t::held );
					state.m_was_attached = entity;
				}

				if( player == reading.m_player )
					take_own( reading, entity );
				else
					take_others( reading, entity );
			}

			follow_paths( reading );
			keep_places( reading );
		}

		bool read_frame( reading_t& reading, const frame_t& frame ) {
			reading.m_failed = !reading.m_entities.read_table_frame( frame );

			if( frame.m_command == command_signon || frame.m_command == command_packet ) {
				if( !walk_messages( frame.m_body, frame.m_body_size, &on_message, &reading ) )
					reading.m_failed = true;

				take_packet( reading );
			}

			return !reading.m_failed;
		}
	}

	bool read_carried( const std::uint8_t* bytes, std::size_t size, std::vector< carried_t >& carried,
	                   std::vector< taken_t >* others, std::vector< object_place_t >* objects ) {
		carried.clear( );

		if( others )
			others->clear( );

		if( objects )
			objects->clear( );

		auto reading       = std::make_unique< reading_t >( );
		reading->m_carried = &carried;
		reading->m_others  = others;
		reading->m_objects = objects;
		reading->m_entities.follow( every_entity, &on_prop, reading.get( ) );
		reading->m_entities.on_leave( &on_leave );

		for( entity_state_t& state : reading->m_states ) {
			state.m_attached = state.m_was_attached = -1;
			state.m_last_moved                      = -1;
		}

		demo_header_t header{ };
		const bool    walked = parse_header( bytes, size, header ) &&
		                    walk_frames( bytes, size, header_size, false,
		                                 [ & ]( const frame_t& frame ) { return read_frame( *reading, frame ); } );

		if( !walked || reading->m_failed || reading->m_player < 0 ) {
			carried.clear( );

			if( others )
				others->clear( );

			if( objects )
				objects->clear( );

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

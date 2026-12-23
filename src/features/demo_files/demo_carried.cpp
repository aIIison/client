#include "demo_carried.h"

#include "demo_entities.h"
#include "demo_messages.h"
#include "demo_reader.h"
#include "demos/demos.h"
#include "text.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <memory>

// what a coop demo's players picked up, and the way each object went, packet by packet.
namespace p2sr::demos {
	namespace {
		constexpr std::size_t max_entities{ 2048 };
		// players are the entities after the world: 1 and 2 in coop.
		constexpr std::int32_t players{ 2 };
		// enough of a guest's packets for catch_window.
		constexpr std::size_t recent_places{ 32 };

		// a place an object moved to, in a packet.
		struct recent_t {
			std::int32_t m_tick{ -1 };
			vector_t     m_position;
		};

		// the networked values of one entity this reader needs.
		struct entity_state_t {
			const char* m_class;  // the server class last in this index; null for none
			bool        m_seen;   // it sent props of its own: its class's baseline is stale
			vector_t    m_angles;
			char        m_name[ 64 ];  // m_iName

			// what this packet did to it.
			bool m_moved;
			bool m_asleep;

			// a player's m_hAttachedObject, now and before; -1 for none.
			std::int32_t m_attached;
			std::int32_t m_was_attached;
			bool         m_attached_changed;

			// the tick of the last packet before this one that moved it; -1 for none.
			std::int32_t m_last_moved;

			// its places in the last packets that moved it, a ring (carried_t::m_coming).
			std::array< recent_t, recent_places > m_recent;
			std::uint8_t                          m_recent_next;
		};

		struct reading_t {
			// the demo, as read so far.
			DemoEntities                               m_entities;
			EntityPlaces                               m_places;
			std::array< entity_state_t, max_entities > m_states{ };
			std::int32_t                               m_player{ -1 };  // the recording player's entity
			std::int32_t                               m_tick{ -1 };
			bool                                       m_failed{ };

			// where the results go; the last two may be null.
			std::vector< carried_t >*      m_carried{ };
			std::vector< taken_t >*        m_others{ };
			std::vector< object_place_t >* m_objects{ };

			// the carried object in hand (-1 for none), and those dropped that still move.
			std::int32_t               m_held{ -1 };
			std::vector< std::size_t > m_settling;
		};

		// -- entities --

		// an entity in the table that isn't the world or a player.
		bool can_be_carried( std::int32_t entity ) noexcept {
			return entity > players && static_cast< std::size_t >( entity ) < max_entities;
		}

		entity_state_t& state_of( reading_t& reading, std::int32_t entity ) noexcept {
			return reading.m_states[ static_cast< std::size_t >( entity ) ];
		}

		// the cubes and balls.
		bool carried_class( const char* class_name ) noexcept {
			for( const char* one :
			     { "CPropWeightedCube", "CPropMonsterBox", "CPropGlassFutbol", "CPropExplodingFutbol" } ) {
				if( std::strcmp( one, class_name ) == 0 )
					return true;
			}

			return false;
		}

		void object_event( reading_t& reading, std::int32_t entity, object_event_t event,
		                   const vector_t& position = { }, const vector_t& angles = { } ) {
			// does anyone want to know?
			if( !reading.m_objects || !can_be_carried( entity ) )
				return;

			const char* class_name = state_of( reading, entity ).m_class;

			if( !class_name || !carried_class( class_name ) )
				return;

			object_place_t object{ };
			object.m_entity = entity;
			object.m_event  = event;

			object.m_place.m_tick         = reading.m_tick;
			object.m_place.m_command_tick = reading.m_tick;
			object.m_place.m_position     = position;
			object.m_place.m_angles       = angles;

			reading.m_objects->push_back( object );
		}

		// -- what the packets send --

		void on_player_prop( entity_state_t& state, const send_prop_t& prop, const prop_value_t& value ) {
			if( prop.m_name != "m_hAttachedObject" )
				return;

			state.m_attached         = handle_index( value );
			state.m_attached_changed = true;
		}

		void on_object_prop( reading_t& reading, std::int32_t entity, const send_prop_t& prop,
		                     const prop_value_t& value ) {
			entity_state_t& state = state_of( reading, entity );

			if( prop.m_name == "m_angRotation" )
				state.m_angles = value.m_vector;

			// a part of its place: the cell bits alone don't move it.
			if( reading.m_places.take( entity, prop, value ) ) {
				state.m_moved = state.m_moved || prop.m_name != "m_cellbits";
				return;
			}

			if( prop.m_name == "m_bAwake" )
				state.m_asleep = value.m_integer == 0;
			else if( prop.m_name == "m_iName" )
				copy_text( state.m_name, sizeof( state.m_name ), value.m_text );
		}

		void on_prop( void* context, std::int32_t entity, const send_prop_t& prop, const prop_value_t& value ) {
			if( entity < 0 || static_cast< std::size_t >( entity ) >= max_entities )
				return;

			auto&           reading    = *static_cast< reading_t* >( context );
			entity_state_t& state      = state_of( reading, entity );
			const char*     class_name = reading.m_entities.entity_class( entity );

			// another entity in the same index starts afresh.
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

			if( entity <= players )
				on_player_prop( state, prop, value );
			else
				on_object_prop( reading, entity, prop, value );
		}

		void on_leave( void* context, std::int32_t entity, bool deleted ) {
			auto& reading = *static_cast< reading_t* >( context );

			if( !deleted || entity < 0 || static_cast< std::size_t >( entity ) >= max_entities )
				return;

			object_event( reading, entity, object_event_t::gone );
			state_of( reading, entity ).m_class = nullptr;
			reading.m_places.forget( entity );
		}

		// false when a packet's entities can't be read.
		bool read_entities( reading_t& reading, const net_message_t& message ) {
			// before the player's slot or the tables there is nothing to follow.
			if( reading.m_player <= 0 || !reading.m_entities.has_tables( ) )
				return true;

			if( reading.m_entities.read_entities( message ) )
				return true;

			reading.m_failed = true;

			return false;
		}

		bool on_message( void* context, const net_message_t& message ) {
			auto& reading = *static_cast< reading_t* >( context );

			switch( message.m_type ) {
			case net_tick:
				reading.m_tick = static_cast< std::int32_t >( message.m_tick );
				return true;

			case net_server_info:
				if( message.m_players == 2 && message.m_slot < 2 )
					reading.m_player = static_cast< std::int32_t >( message.m_slot ) + 1;

				return true;

			case net_create_string_table:
			case net_update_string_table:
				reading.m_entities.take_string_table( message );
				return true;

			case net_packet_entities:
				return read_entities( reading, message );

			default:
				return true;
			}
		}

		// -- the paths --

		// a point of the carried object's path at this packet; one per tick.
		void add_point( reading_t& reading, carried_t& carried ) {
			demo_moment_t point{ };

			if( !reading.m_places.position( carried.m_entity, point.m_position ) )
				return;

			point.m_tick         = reading.m_tick;
			point.m_command_tick = reading.m_tick;
			point.m_angles       = state_of( reading, carried.m_entity ).m_angles;

			// a second packet of the same tick says it better.
			if( !carried.m_path.empty( ) && carried.m_path.back( ).m_tick >= point.m_tick )
				carried.m_path.back( ) = point;
			else
				carried.m_path.push_back( point );
		}

		// a dropped object's path ends here.
		void settle( reading_t& reading, std::size_t index ) {
			std::vector< std::size_t >& settling = reading.m_settling;
			settling.erase( std::remove( settling.begin( ), settling.end( ), index ), settling.end( ) );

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

			// from the newest back.
			for( std::size_t back = 1; back <= recent_places; ++back ) {
				const std::size_t slot = ( state.m_recent_next + recent_places - back ) % recent_places;
				const recent_t&   one  = state.m_recent[ slot ];

				// it wasn't seen, lay still for a while, or that is too long ago.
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

		// -- the players' hands --

		// the other player took an entity or let go of theirs.
		void take_others( reading_t& reading, std::int32_t entity ) {
			// what they had in hand is dropped.
			if( reading.m_others && !reading.m_others->empty( ) && reading.m_others->back( ).m_dropped < 0 )
				reading.m_others->back( ).m_dropped = reading.m_tick;

			if( !can_be_carried( entity ) )
				return;

			taken( reading, entity );

			if( !reading.m_others )
				return;

			// what they hold from now on.
			taken_t other{ };
			other.m_entity  = entity;
			other.m_tick    = reading.m_tick;
			other.m_dropped = -1;

			const char* class_name = reading.m_entities.entity_class( entity );
			copy_text( other.m_class, sizeof( other.m_class ), class_name ? class_name : "" );
			copy_text( other.m_name, sizeof( other.m_name ), state_of( reading, entity ).m_name );

			reading.m_others->push_back( other );
		}

		// the player let go of what they had in hand: it is followed until it rests.
		void drop_held( reading_t& reading ) {
			const auto held = static_cast< std::size_t >( reading.m_held );

			( *reading.m_carried )[ held ].m_dropped = reading.m_tick;
			reading.m_settling.push_back( held );
			reading.m_held = -1;
		}

		// the player's hands hold another entity than before, or none.
		void take_own( reading_t& reading, std::int32_t entity ) {
			std::vector< carried_t >& carried = *reading.m_carried;

			// is it still the same one?
			const bool holding = reading.m_held >= 0;
			const auto held    = holding ? carried[ static_cast< std::size_t >( reading.m_held ) ].m_entity : -1;

			if( entity == held )
				return;

			if( holding )
				drop_held( reading );

			if( !can_be_carried( entity ) )
				return;

			taken( reading, entity );

			// what it is.
			const entity_state_t& state      = state_of( reading, entity );
			const char*           class_name = reading.m_entities.entity_class( entity );

			carried_t picked{ };
			picked.m_entity = entity;
			copy_text( picked.m_class, sizeof( picked.m_class ), class_name ? class_name : "" );
			copy_text( picked.m_name, sizeof( picked.m_name ), state.m_name );

			// held from this packet on, with no end yet.
			picked.m_picked  = reading.m_tick;
			picked.m_held    = reading.m_tick;
			picked.m_dropped = -1;
			picked.m_rest    = -1;

			// how it came to the player.
			picked.m_moved = state.m_last_moved;
			coming( state, reading.m_tick, picked.m_coming );

			reading.m_held = static_cast< std::int32_t >( carried.size( ) );
			carried.push_back( std::move( picked ) );
			add_point( reading, carried.back( ) );
		}

		// did this packet change what a player holds?
		void take_hands( reading_t& reading, std::int32_t player ) {
			entity_state_t& state = state_of( reading, player );

			if( !state.m_attached_changed )
				return;

			state.m_attached_changed = false;

			// the object from before is dropped, and the new one held.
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

		// -- after a packet --

		// the path of what is in hand.
		void follow_held( reading_t& reading ) {
			if( reading.m_held < 0 )
				return;

			carried_t& in_hand = ( *reading.m_carried )[ static_cast< std::size_t >( reading.m_held ) ];
			in_hand.m_held     = reading.m_tick;

			if( state_of( reading, in_hand.m_entity ).m_moved )
				add_point( reading, in_hand );
		}

		// the path of a dropped object until it rests.
		void follow_dropped( reading_t& reading, std::size_t index ) {
			carried_t&            dropped = ( *reading.m_carried )[ index ];
			const entity_state_t& state   = state_of( reading, dropped.m_entity );

			// is it gone, or another entity in its index?
			const char* now = reading.m_entities.entity_class( dropped.m_entity );

			if( !now || std::strcmp( now, dropped.m_class ) != 0 ) {
				settle( reading, index );
				return;
			}

			if( state.m_moved )
				add_point( reading, dropped );

			// does it lie still, or was it followed for long enough?
			if( state.m_asleep || reading.m_tick - dropped.m_dropped >= longest_settle )
				settle( reading, index );
		}

		// each entity's last places, for the way it came by when it is taken.
		void keep_places( reading_t& reading ) {
			for( std::size_t index = 0; index < max_entities; ++index ) {
				const auto      entity = static_cast< std::int32_t >( index );
				entity_state_t& state  = reading.m_states[ index ];
				vector_t        at{ };

				// where did this packet move it?
				if( state.m_moved && reading.m_places.position( entity, at ) ) {
					recent_t& recent  = state.m_recent[ state.m_recent_next ];
					recent.m_tick     = reading.m_tick;
					recent.m_position = at;

					state.m_recent_next = static_cast< std::uint8_t >( ( state.m_recent_next + 1 ) % recent_places );
					object_event( reading, entity, object_event_t::moved, at, state.m_angles );
				}

				if( state.m_moved )
					state.m_last_moved = reading.m_tick;

				// the next packet starts over.
				state.m_moved  = false;
				state.m_asleep = false;
			}
		}

		// who took or let go of what, and where it went.
		void take_packet( reading_t& reading ) {
			if( reading.m_tick < 0 || reading.m_player <= 0 )
				return;

			for( std::int32_t player = 1; player <= players; ++player )
				take_hands( reading, player );

			follow_held( reading );

			// from the last, as one that settles leaves the list.
			for( std::size_t at = reading.m_settling.size( ); at-- > 0; )
				follow_dropped( reading, reading.m_settling[ at ] );

			keep_places( reading );
		}

		bool read_frame( reading_t& reading, const frame_t& frame ) {
			reading.m_failed = !reading.m_entities.read_table_frame( frame );

			// only these hold messages.
			if( frame.m_command != command_signon && frame.m_command != command_packet )
				return !reading.m_failed;

			if( !walk_messages( frame.m_body, frame.m_body_size, &on_message, &reading ) )
				reading.m_failed = true;

			take_packet( reading );

			return !reading.m_failed;
		}

		// -- the demo --

		// follows every entity through the demo; false when it isn't a coop one or can't be read to its end.
		bool walk_demo( reading_t& reading, const std::uint8_t* bytes, std::size_t size ) {
			reading.m_entities.follow( every_entity, &on_prop, &reading );
			reading.m_entities.on_leave( &on_leave );

			// nobody holds anything, and nothing has moved.
			for( entity_state_t& state : reading.m_states ) {
				state.m_attached     = -1;
				state.m_was_attached = -1;
				state.m_last_moved   = -1;
			}

			demo_header_t header{ };

			if( !parse_header( bytes, size, header ) )
				return false;

			const bool walked = walk_frames( bytes, size, header_size, false,
			                                 [ & ]( const frame_t& frame ) { return read_frame( reading, frame ); } );

			return walked && !reading.m_failed && reading.m_player >= 0;
		}

		void clear_results( reading_t& reading ) {
			reading.m_carried->clear( );

			if( reading.m_others )
				reading.m_others->clear( );

			if( reading.m_objects )
				reading.m_objects->clear( );
		}
	}

	bool read_carried( const std::uint8_t* bytes, std::size_t size, std::vector< carried_t >& carried,
	                   std::vector< taken_t >* others, std::vector< object_place_t >* objects ) {
		auto reading       = std::make_unique< reading_t >( );
		reading->m_carried = &carried;
		reading->m_others  = others;
		reading->m_objects = objects;

		clear_results( *reading );

		if( !walk_demo( *reading, bytes, size ) ) {
			clear_results( *reading );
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

#include "demo_gates.h"

#include "demo_messages.h"
#include "demo_reader.h"
#include "demos.h"
#include "text.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>

namespace p2sr::demos {
	namespace {
		constexpr std::size_t prop_count{ 5 };

		// the gate prop a send prop is; false for none.
		bool gate_prop( const char* name, gate_prop_t& prop ) noexcept {
			if( std::strcmp( name, "m_nSequence" ) == 0 )
				prop = gate_prop_t::sequence;
			else if( std::strcmp( name, "m_flPlaybackRate" ) == 0 )
				prop = gate_prop_t::playback_rate;
			else if( std::strcmp( name, "m_bDisabled" ) == 0 )
				prop = gate_prop_t::disabled;
			else if( std::strcmp( name, "m_movementType" ) == 0 )
				prop = gate_prop_t::movement;
			else if( std::strcmp( name, "m_bActivated" ) == 0 )
				prop = gate_prop_t::activated;
			else
				return false;
			return true;
		}

		// the props each kind of gate changes by.
		bool watched( gate_kind_t kind, gate_prop_t prop ) noexcept {
			switch( kind ) {
			case gate_kind_t::door:
				return prop == gate_prop_t::sequence || prop == gate_prop_t::playback_rate;
			case gate_kind_t::fizzler:
				return prop == gate_prop_t::disabled;
			case gate_kind_t::mover:
				return prop == gate_prop_t::movement;
			case gate_kind_t::portal:
				return prop == gate_prop_t::activated;
			case gate_kind_t::pickup:
				break;
			}
			return false;
		}

		bool names_door( const char* name ) noexcept {
			for( const char* at = name; *at; ++at ) {
				if( std::tolower( static_cast< unsigned char >( at[ 0 ] ) ) == 'd' && std::strncmp( at + 1, "oor", 3 ) == 0 )
					return true;
			}
			return false;
		}

		struct reading_t {
			DemoEntities m_entities;
			GateTracker  m_tracker;
			std::int32_t m_tick{ -1 };
			std::uint8_t m_seen{ };
			bool         m_failed{ };
		};

		void on_prop( void* context, std::int32_t entity, const send_prop_t& prop, const prop_value_t& value ) {
			auto&       reading    = *static_cast< reading_t* >( context );
			const char* class_name = reading.m_entities.entity_class( entity );
			reading.m_tracker.prop( entity, class_name ? class_name : "", prop, value, reading.m_entities.from_baseline( ) );
		}

		bool on_message( void* context, const net_message_t& message ) {
			auto& reading = *static_cast< reading_t* >( context );
			if( message.m_type == net_tick )
				reading.m_tick = static_cast< std::int32_t >( message.m_tick );
			else if( message.m_type == net_packet_entities && reading.m_entities.has_tables( ) && !reading.m_entities.read_entities( message ) ) {
				reading.m_failed = true;
				return false;
			}
			return true;
		}

		bool same_change( const gate_change_t& left, const gate_change_t& right ) noexcept {
			return left.m_entity == right.m_entity && left.m_kind == right.m_kind && left.m_prop == right.m_prop && left.m_value == right.m_value &&
			       std::strcmp( left.m_name, right.m_name ) == 0 && std::abs( left.m_tick - right.m_tick ) <= gate_merge_ticks;
		}

		bool sent( const vector_t& position ) noexcept {
			return position.m_x != 0.0f || position.m_y != 0.0f || position.m_z != 0.0f;
		}

		// a portal placed again elsewhere while it was up: further than this.
		constexpr float portal_moved{ 1.0f };

		// the gate a change is part of: a door's entities by the name before
		// its last '-', a portal by whose and which it is.
		std::string gate_name( const gate_change_t& change ) {
			if( change.m_kind == gate_kind_t::portal ) {
				const char* whose = change.m_owner == 1 ? "blue " : change.m_owner == 2 ? "orange "
				                                                                        : "";
				return std::string{ whose } + "portal " + std::to_string( change.m_portal );
			}
			const char* dash = std::strrchr( change.m_name, '-' );
			if( change.m_kind == gate_kind_t::door && dash && dash != change.m_name )
				return std::string( change.m_name, static_cast< std::size_t >( dash - change.m_name ) );
			return change.m_name;
		}

		// a gate being built: its entities' origins added up.
		struct building_t {
			std::string  m_name;
			gate_kind_t  m_kind;
			std::size_t  m_gate;
			bool         m_open;
			vector_t     m_sum;
			std::int32_t m_count;
		};
	}

	const char* gate_kind_name( gate_kind_t kind ) noexcept {
		switch( kind ) {
		case gate_kind_t::door:
			return "door";
		case gate_kind_t::fizzler:
			return "fizzler";
		case gate_kind_t::mover:
			return "mover";
		case gate_kind_t::portal:
			return "portal";
		case gate_kind_t::pickup:
			return "pickup";
		}
		return "?";
	}

	bool gate_kind( const char* class_name, const char* name, gate_kind_t& kind ) noexcept {
		if( std::strcmp( class_name, "CProp_Portal" ) == 0 ) {
			kind = gate_kind_t::portal;
			return true;
		}
		if( !name || !name[ 0 ] )
			return false;
		if( std::strcmp( class_name, "CTriggerPortalCleanser" ) == 0 )
			kind = gate_kind_t::fizzler;
		else if( std::strcmp( class_name, "CFuncMoveLinear" ) == 0 || std::strcmp( class_name, "CBaseDoor" ) == 0 )
			kind = gate_kind_t::mover;
		else if( ( std::strcmp( class_name, "CBaseAnimating" ) == 0 || std::strcmp( class_name, "CDynamicProp" ) == 0 ) && names_door( name ) )
			kind = gate_kind_t::door;
		else
			return false;
		return true;
	}

	void GateTracker::prop( std::int32_t index, const char* class_name, const send_prop_t& prop, const prop_value_t& value, bool from_baseline ) {
		entity_t& entity = m_entities[ index ];
		// another entity in the same index starts afresh.
		if( std::strcmp( entity.m_class, class_name ) != 0 ) {
			entity = { };
			copy_text( entity.m_class, sizeof( entity.m_class ), class_name );
		}
		if( from_baseline && entity.m_seen )
			return;
		if( !entity.m_touched ) {
			entity.m_touched = true;
			m_in_packet.push_back( index );
		}

		const char* name = prop.m_name.c_str( );
		gate_prop_t which{ };
		if( entity.m_origin.take( prop, value ) )
			return;
		if( std::strcmp( name, "m_iName" ) == 0 )
			copy_text( entity.m_name, sizeof( entity.m_name ), value.m_text );
		else if( std::strcmp( name, "m_hFiredByPlayer" ) == 0 )
			entity.m_owner = static_cast< std::uint64_t >( value.m_integer ) == no_handle ? 0 : static_cast< std::int32_t >( value.m_integer & handle_index_mask );
		else if( std::strcmp( name, "m_bIsPortal2" ) == 0 )
			entity.m_portal = value.m_integer != 0 ? 2 : 1;
		else if( gate_prop( name, which ) ) {
			const auto at          = static_cast< std::size_t >( which );
			entity.m_pending[ at ] = prop.m_type == prop_float ? static_cast< std::int64_t >( std::lround( value.m_float ) ) : value.m_integer;
			entity.m_sent          = static_cast< std::uint8_t >( entity.m_sent | ( 1u << at ) );
		}
	}

	void GateTracker::packet( std::int32_t tick, std::uint8_t seen, std::vector< gate_change_t >& changes ) {
		for( const std::int32_t index : m_in_packet ) {
			entity_t&   entity = m_entities[ index ];
			gate_kind_t kind{ };
			const bool  gate = gate_kind( entity.m_class, entity.m_name, kind );
			for( std::size_t at = 0; at < prop_count; ++at ) {
				const std::uint8_t bit = static_cast< std::uint8_t >( 1u << at );
				if( ( entity.m_sent & bit ) == 0 )
					continue;
				const std::int64_t value = entity.m_pending[ at ];
				const bool         moved = ( entity.m_known & bit ) != 0 && entity.m_values[ at ] != value;
				entity.m_values[ at ]    = value;
				entity.m_known           = static_cast< std::uint8_t >( entity.m_known | bit );
				if( gate && moved && watched( kind, static_cast< gate_prop_t >( at ) ) )
					add( index, entity, kind, static_cast< gate_prop_t >( at ), value, tick, seen, changes );
			}

			// a portal up that moved was placed again elsewhere.
			vector_t   position{ };
			const bool placed = entity.m_origin.position( position );
			const auto up     = static_cast< std::size_t >( gate_prop_t::activated );
			if( gate && kind == gate_kind_t::portal && placed && entity.m_placed && ( entity.m_sent & ( 1u << up ) ) == 0 && entity.m_values[ up ] == 1 &&
			    ( std::fabs( position.m_x - entity.m_position.m_x ) > portal_moved || std::fabs( position.m_y - entity.m_position.m_y ) > portal_moved ||
			      std::fabs( position.m_z - entity.m_position.m_z ) > portal_moved ) )
				add( index, entity, kind, gate_prop_t::activated, 1, tick, seen, changes );
			entity.m_position = position;
			entity.m_placed   = placed;
			entity.m_sent     = 0;
			entity.m_touched  = false;
			entity.m_seen     = true;
		}
		m_in_packet.clear( );
	}

	void GateTracker::add( std::int32_t index, const entity_t& entity, gate_kind_t kind, gate_prop_t prop, std::int64_t value, std::int32_t tick, std::uint8_t seen,
	                       std::vector< gate_change_t >& changes ) {
		gate_change_t change{ };
		change.m_tick   = tick;
		change.m_entity = index;
		change.m_kind   = kind;
		change.m_prop   = prop;
		change.m_value  = value;
		copy_text( change.m_name, sizeof( change.m_name ), entity.m_name );
		entity.m_origin.position( change.m_position );
		change.m_owner  = entity.m_owner;
		change.m_portal = entity.m_portal;
		change.m_seen   = seen;
		changes.push_back( change );
	}

	bool read_gate_changes( const std::uint8_t* bytes, std::size_t size, std::uint8_t seen, std::vector< gate_change_t >& changes ) {
		changes.clear( );
		auto reading    = std::make_unique< reading_t >( );
		reading->m_seen = seen;
		reading->m_entities.follow( every_entity, &on_prop, reading.get( ) );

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
                                    else
                                        reading->m_tracker.packet( reading->m_tick, reading->m_seen, changes );
                                }
                                return !reading->m_failed;
                            } );
		std::stable_sort( changes.begin( ), changes.end( ), []( const gate_change_t& left, const gate_change_t& right ) {
			return left.m_tick < right.m_tick;
		} );
		return walked && !reading->m_failed;
	}

	void merge_changes( std::vector< gate_change_t >& changes, const std::vector< gate_change_t >& other ) {
		const std::size_t own = changes.size( );
		for( const gate_change_t& change : other ) {
			const auto end  = changes.begin( ) + static_cast< std::ptrdiff_t >( own );
			const auto same = std::find_if( changes.begin( ), end, [ & ]( const gate_change_t& known ) {
				return same_change( known, change ) && ( known.m_seen & change.m_seen ) == 0;
			} );
			if( same == end ) {
				changes.push_back( change );
				continue;
			}
			same->m_seen = static_cast< std::uint8_t >( same->m_seen | change.m_seen );
			if( change.m_tick < same->m_tick ) {
				same->m_tick     = change.m_tick;
				same->m_position = change.m_position;
			}
		}
		std::stable_sort( changes.begin( ), changes.end( ), []( const gate_change_t& left, const gate_change_t& right ) {
			return left.m_tick < right.m_tick;
		} );
	}

	std::vector< gate_t > gates_from( const std::vector< gate_change_t >& changes ) {
		std::vector< gate_t >                    gates;
		std::vector< building_t >                building;
		std::unordered_map< std::int32_t, bool > door_open;  // each door entity's
		for( const gate_change_t& change : changes ) {
			bool opens{ }, closes{ };
			switch( change.m_kind ) {
			case gate_kind_t::door: {
				bool& open = door_open[ change.m_entity ];
				if( change.m_prop == gate_prop_t::sequence ) {
					open   = !open;
					opens  = open;
					closes = !open;
				} else if( change.m_value != 0 && !open )
					opens = open = true;
				break;
			}
			case gate_kind_t::fizzler:
			case gate_kind_t::portal:
			case gate_kind_t::mover:
				opens  = change.m_value != 0;
				closes = !opens;
				break;
			case gate_kind_t::pickup:
				break;
			}

			const std::string name = gate_name( change );
			auto              in   = std::find_if( building.begin( ), building.end( ), [ & ]( const building_t& gate ) {
                return gate.m_kind == change.m_kind && gate.m_name == name;
            } );
			// a portal placed again elsewhere: the last place closes.
			if( in != building.end( ) && in->m_open && ( closes || change.m_kind == gate_kind_t::portal ) ) {
				gates[ in->m_gate ].m_close = change.m_tick;
				in->m_open                  = false;
			}
			if( !opens )
				continue;
			if( in == building.end( ) ) {
				building.push_back( { name, change.m_kind, 0, false, { }, 0 } );
				in = building.end( ) - 1;
			}
			if( !in->m_open ) {
				gate_t gate{ };
				copy_text( gate.m_name, sizeof( gate.m_name ), name );
				gate.m_kind   = change.m_kind;
				gate.m_open   = change.m_tick;
				gate.m_close  = -1;
				gate.m_owner  = change.m_kind == gate_kind_t::portal ? change.m_owner : 0;
				gate.m_portal = change.m_kind == gate_kind_t::portal ? change.m_portal : 0;
				in->m_gate    = gates.size( );
				in->m_open    = true;
				in->m_sum     = { };
				in->m_count   = 0;
				gates.push_back( gate );
			}
			gate_t& gate = gates[ in->m_gate ];
			gate.m_seen  = static_cast< std::uint8_t >( gate.m_seen | change.m_seen );
			if( sent( change.m_position ) ) {
				in->m_sum = { in->m_sum.m_x + change.m_position.m_x, in->m_sum.m_y + change.m_position.m_y, in->m_sum.m_z + change.m_position.m_z };
				++in->m_count;
				const float count = static_cast< float >( in->m_count );
				gate.m_position   = { in->m_sum.m_x / count, in->m_sum.m_y / count, in->m_sum.m_z / count };
			}
		}
		return gates;
	}
}

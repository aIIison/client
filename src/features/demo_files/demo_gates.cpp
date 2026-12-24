#include "demo_gates.h"

#include "text.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <utility>

// a coop run's gates: the changes of a demo's doors, fizzlers and portals, and the openings they make.
namespace p2sr::demos {
	namespace {
		// a portal placed again elsewhere while it was up: further than this.
		constexpr float portal_moved{ 1.0f };

		// -- the props --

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
			else if( std::strcmp( name, "m_bEnabled" ) == 0 )
				prop = gate_prop_t::enabled;
			else if( std::strcmp( name, "m_bActive" ) == 0 )
				prop = gate_prop_t::active;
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

			case gate_kind_t::projector:
				return prop == gate_prop_t::enabled;

			case gate_kind_t::sprayer:
				return prop == gate_prop_t::active;

			case gate_kind_t::pickup:
			case gate_kind_t::catches:
				break;
			}

			return false;
		}

		// a prop's value as a gate keeps it: a float's rounded to a whole number.
		std::int64_t whole_value( const send_prop_t& prop, const prop_value_t& value ) noexcept {
			if( prop.m_type == sdk::DPT_Float )
				return static_cast< std::int64_t >( std::lround( value.m_float ) );

			return value.m_integer;
		}

		// did it move on any axis?
		bool apart( const vector_t& one, const vector_t& other ) noexcept {
			return std::fabs( one.m_x - other.m_x ) > portal_moved || std::fabs( one.m_y - other.m_y ) > portal_moved ||
			       std::fabs( one.m_z - other.m_z ) > portal_moved;
		}

		// -- the demo --

		struct reading_t {
			DemoEntities                  m_entities;
			GateTracker                   m_tracker;
			std::uint8_t                  m_seen{ };     // whose demo it is
			std::vector< gate_change_t >* m_changes{ };  // where the results go
		};

		void on_prop( void* context, std::int32_t entity, const send_prop_t& prop, const prop_value_t& value ) {
			auto&       reading    = *static_cast< reading_t* >( context );
			const char* class_name = reading.m_entities.entity_class( entity );

			reading.m_tracker.prop( entity, class_name ? class_name : "", prop, value,
			                        reading.m_entities.from_baseline( ) );
		}

		void on_packet( void* context, std::int32_t tick ) {
			auto& reading = *static_cast< reading_t* >( context );
			reading.m_tracker.packet( tick, reading.m_seen, *reading.m_changes );
		}

		// -- the changes --

		// one change that both demos saw: of the same entity to the same value, about then.
		bool same_change( const gate_change_t& left, const gate_change_t& right ) noexcept {
			if( left.m_entity != right.m_entity || left.m_kind != right.m_kind )
				return false;

			if( left.m_prop != right.m_prop || left.m_value != right.m_value )
				return false;

			return std::strcmp( left.m_name, right.m_name ) == 0 &&
			       std::abs( left.m_tick - right.m_tick ) <= gate_merge_ticks;
		}

		void sort_by_tick( std::vector< gate_change_t >& changes ) {
			std::stable_sort(
			    changes.begin( ), changes.end( ),
			    []( const gate_change_t& left, const gate_change_t& right ) { return left.m_tick < right.m_tick; } );
		}
	}

	// -- what is a gate --

	bool names_door( const char* name ) noexcept {
		for( const char* at = name; *at; ++at ) {
			if( std::tolower( static_cast< unsigned char >( at[ 0 ] ) ) == 'd' &&
			    std::strncmp( at + 1, "oor", 3 ) == 0 )
				return true;
		}

		return false;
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

		case gate_kind_t::catches:
			return "catch";

		case gate_kind_t::projector:
			return "projector";

		case gate_kind_t::sprayer:
			return "sprayer";
		}

		return "?";
	}

	bool gate_kind( const char* class_name, const char* name, gate_kind_t& kind ) noexcept {
		if( std::strcmp( class_name, "CProp_Portal" ) == 0 ) {
			kind = gate_kind_t::portal;
			return true;
		}

		// the rest count only with a name.
		if( !name || !name[ 0 ] )
			return false;

		const auto is = [ class_name ]( const char* one ) { return std::strcmp( class_name, one ) == 0; };

		if( is( "CTriggerPortalCleanser" ) )
			kind = gate_kind_t::fizzler;
		else if( is( "CFuncMoveLinear" ) || is( "CBaseDoor" ) )
			kind = gate_kind_t::mover;
		else if( is( "CBaseProjector" ) || is( "CPropTractorBeamProjector" ) )
			kind = gate_kind_t::projector;
		else if( is( "CPaintSprayer" ) )
			kind = gate_kind_t::sprayer;
		else if( ( is( "CBaseAnimating" ) || is( "CDynamicProp" ) ) && names_door( name ) )
			kind = gate_kind_t::door;
		else
			return false;

		return true;
	}

	// -- following the entities --

	void GateTracker::prop( std::int32_t index, const char* class_name, const send_prop_t& prop,
	                        const prop_value_t& value, bool from_baseline ) {
		entity_t& entity = m_entities[ index ];

		// another entity in the same index starts afresh.
		if( std::strcmp( entity.m_class, class_name ) != 0 ) {
			entity = { };
			m_places.forget( index );
			copy_text( entity.m_class, sizeof( entity.m_class ), class_name );
		}

		// a baseline is stale for one seen before.
		if( from_baseline && entity.m_seen )
			return;

		// the packet's end looks at each entity it touched.
		if( !entity.m_touched ) {
			entity.m_touched = true;
			m_in_packet.push_back( index );
		}

		if( m_places.take( index, prop, value ) )
			return;

		// keep what it says about the gate.
		const char* name = prop.m_name.c_str( );
		gate_prop_t which{ };

		if( std::strcmp( name, "m_iName" ) == 0 )
			copy_text( entity.m_name, sizeof( entity.m_name ), value.m_text );
		else if( std::strcmp( name, "m_hFiredByPlayer" ) == 0 )
			entity.m_owner = std::max( 0, handle_index( value ) );
		else if( std::strcmp( name, "m_bIsPortal2" ) == 0 )
			entity.m_portal = value.m_integer != 0 ? 2 : 1;
		else if( std::strcmp( name, "m_qAbsAngle" ) == 0 )
			entity.m_angles = value.m_vector;
		else if( gate_prop( name, which ) ) {
			const auto at          = static_cast< std::size_t >( which );
			entity.m_pending[ at ] = whole_value( prop, value );
			entity.m_sent          = static_cast< std::uint8_t >( entity.m_sent | ( 1u << at ) );
		}
	}

	void GateTracker::packet( std::int32_t tick, std::uint8_t seen, std::vector< gate_change_t >& changes ) {
		packet_t packet{ };
		packet.m_tick    = tick;
		packet.m_seen    = seen;
		packet.m_changes = &changes;

		for( const std::int32_t index : m_in_packet ) {
			entity_t& entity = m_entities[ index ];
			entity.m_gate    = gate_kind( entity.m_class, entity.m_name, entity.m_kind );

			take_props( packet, index, entity );
			take_place( packet, index, entity );

			// the next packet starts over.
			entity.m_sent    = 0;
			entity.m_touched = false;
			entity.m_seen    = true;
		}

		m_in_packet.clear( );
	}

	// the values this packet sent: one that differs from the last known is a change.
	void GateTracker::take_props( const packet_t& packet, std::int32_t index, entity_t& entity ) const {
		for( std::size_t at = 0; at < gate_prop_count; ++at ) {
			const auto prop = static_cast< gate_prop_t >( at );
			const auto bit  = static_cast< std::uint8_t >( 1u << at );

			if( ( entity.m_sent & bit ) == 0 )
				continue;

			// the first one seen is never a change.
			const std::int64_t value   = entity.m_pending[ at ];
			const bool         changed = ( entity.m_known & bit ) != 0 && entity.m_values[ at ] != value;

			entity.m_values[ at ] = value;
			entity.m_known        = static_cast< std::uint8_t >( entity.m_known | bit );

			if( entity.m_gate && changed && watched( entity.m_kind, prop ) )
				add( packet, index, entity, prop, value );
		}
	}

	// where the entity is after the packet: a portal up that moved was placed again elsewhere.
	void GateTracker::take_place( const packet_t& packet, std::int32_t index, entity_t& entity ) const {
		vector_t   position{ };
		const bool placed = m_places.position( index, position );

		if( placed && stayed_up( entity ) && apart( position, entity.m_position ) )
			add( packet, index, entity, gate_prop_t::activated, 1 );

		entity.m_position = position;
		entity.m_placed   = placed;
	}

	// a portal that was up somewhere, and wasn't told otherwise by this packet.
	bool GateTracker::stayed_up( const entity_t& entity ) noexcept {
		if( !entity.m_gate || entity.m_kind != gate_kind_t::portal || !entity.m_placed )
			return false;

		const auto up = static_cast< std::size_t >( gate_prop_t::activated );

		return ( entity.m_sent & ( 1u << up ) ) == 0 && entity.m_values[ up ] == 1;
	}

	void GateTracker::add( const packet_t& packet, std::int32_t index, const entity_t& entity, gate_prop_t prop,
	                       std::int64_t value ) const {
		gate_change_t change{ };

		// what changed, and when.
		change.m_tick  = packet.m_tick;
		change.m_kind  = entity.m_kind;
		change.m_prop  = prop;
		change.m_value = value;
		change.m_seen  = packet.m_seen;

		// of which entity, and where it is.
		change.m_entity = index;
		copy_text( change.m_name, sizeof( change.m_name ), entity.m_name );
		m_places.position( index, change.m_position );
		change.m_angles = entity.m_angles;
		change.m_owner  = entity.m_owner;
		change.m_portal = entity.m_portal;

		packet.m_changes->push_back( change );
	}

	// -- a demo's changes --

	bool read_gate_changes( const std::uint8_t* bytes, std::size_t size, std::uint8_t seen,
	                        std::vector< gate_change_t >& changes ) {
		changes.clear( );

		auto reading       = std::make_unique< reading_t >( );
		reading->m_seen    = seen;
		reading->m_changes = &changes;
		reading->m_entities.follow( every_entity, &on_prop, reading.get( ) );

		const bool walked = walk_entity_packets( bytes, size, reading->m_entities, &on_packet, reading.get( ) );
		sort_by_tick( changes );

		return walked;
	}

	void merge_changes( std::vector< gate_change_t >& changes, const std::vector< gate_change_t >& other ) {
		const std::size_t own = changes.size( );

		for( const gate_change_t& change : other ) {
			// is it one of ours, that this demo hasn't been matched to yet?
			const auto end  = changes.begin( ) + static_cast< std::ptrdiff_t >( own );
			const auto same = std::find_if( changes.begin( ), end, [ & ]( const gate_change_t& known ) {
				return same_change( known, change ) && ( known.m_seen & change.m_seen ) == 0;
			} );

			if( same == end ) {
				changes.push_back( change );
				continue;
			}

			// both saw it, and the earlier tick is the change's.
			same->m_seen = static_cast< std::uint8_t >( same->m_seen | change.m_seen );

			if( change.m_tick < same->m_tick ) {
				same->m_tick     = change.m_tick;
				same->m_position = change.m_position;
				same->m_angles   = change.m_angles;
			}
		}

		sort_by_tick( changes );
	}

	// -- the gates in the changes --

	namespace {
		// what a change does to its gate; neither for one that only goes on.
		struct effect_t {
			bool m_opens{ };
			bool m_closes{ };
		};

		// one gate, over all its openings.
		struct building_t {
			gate_kind_t m_kind{ };
			std::string m_name;

			// its last opening, and whether that goes on.
			std::size_t m_gate{ };
			bool        m_open{ };

			// that opening's entities' origins added up.
			vector_t     m_sum{ };
			std::int32_t m_count{ };
		};

		// a door's entity has no state of its own: each new animation turns it over.
		effect_t door_effect( const gate_change_t& change, bool& open ) noexcept {
			effect_t effect{ };

			if( change.m_prop == gate_prop_t::sequence ) {
				open            = !open;
				effect.m_opens  = open;
				effect.m_closes = !open;
			}
			else if( change.m_value != 0 && !open ) {
				open           = true;
				effect.m_opens = true;
			}

			return effect;
		}

		// open is what a door's entity is now.
		effect_t effect_of( const gate_change_t& change, bool& open ) noexcept {
			effect_t effect{ };

			switch( change.m_kind ) {
			case gate_kind_t::door:
				return door_effect( change, open );

			case gate_kind_t::fizzler:
			case gate_kind_t::portal:
			case gate_kind_t::mover:
			case gate_kind_t::projector:
			case gate_kind_t::sprayer:
				effect.m_opens  = change.m_value != 0;
				effect.m_closes = !effect.m_opens;
				break;

			case gate_kind_t::pickup:
			case gate_kind_t::catches:
				break;
			}

			return effect;
		}

		// whose portal it is, before its number.
		const char* owner_word( std::int32_t owner ) noexcept {
			switch( owner ) {
			case 1:
				return "blue ";

			case 2:
				return "orange ";

			default:
				return "";
			}
		}

		// the gate a change is part of: a door's entities by the name before
		// its last '-', a portal by whose and which it is.
		std::string gate_name( const gate_change_t& change ) {
			if( change.m_kind == gate_kind_t::portal )
				return std::string{ owner_word( change.m_owner ) } + "portal " + std::to_string( change.m_portal );

			const char* dash = std::strrchr( change.m_name, '-' );

			if( change.m_kind == gate_kind_t::door && dash && dash != change.m_name )
				return std::string( change.m_name, static_cast< std::size_t >( dash - change.m_name ) );

			return change.m_name;
		}

		gate_t new_gate( const gate_change_t& change, const std::string& name ) {
			gate_t gate{ };
			copy_text( gate.m_name, sizeof( gate.m_name ), name );
			gate.m_kind   = change.m_kind;
			gate.m_open   = change.m_tick;
			gate.m_close  = -1;
			gate.m_entity = change.m_entity;
			gate.m_prop   = change.m_prop;

			// whose, which and its facing are a portal's only.
			if( change.m_kind == gate_kind_t::portal ) {
				gate.m_owner  = change.m_owner;
				gate.m_portal = change.m_portal;
				gate.m_angles = change.m_angles;
			}

			return gate;
		}

		// a value of the gate's prop it has while open, once.
		void add_value( gate_t& gate, const gate_change_t& change ) noexcept {
			const std::int64_t* begin = gate.m_values;
			const std::int64_t* end   = begin + gate.m_value_count;

			// is it another prop's, one too many, or known already?
			if( change.m_prop != gate.m_prop || gate.m_value_count >= 4 ||
			    std::find( begin, end, change.m_value ) != end )
				return;

			gate.m_values[ gate.m_value_count++ ] = change.m_value;
		}

		// the gate's middle, once more of its entities are known.
		void add_origin( building_t& building, gate_t& gate, const vector_t& origin ) noexcept {
			// it is zero when the packets didn't say.
			if( origin.m_x == 0.0f && origin.m_y == 0.0f && origin.m_z == 0.0f )
				return;

			vector_t& sum = building.m_sum;
			sum           = { sum.m_x + origin.m_x, sum.m_y + origin.m_y, sum.m_z + origin.m_z };
			++building.m_count;

			const float count = static_cast< float >( building.m_count );
			gate.m_position   = { sum.m_x / count, sum.m_y / count, sum.m_z / count };
		}

		// the gate a change is part of, new when it is the first.
		building_t& building_of( std::vector< building_t >& buildings, const gate_change_t& change ) {
			std::string name = gate_name( change );

			for( building_t& building : buildings ) {
				if( building.m_kind == change.m_kind && building.m_name == name )
					return building;
			}

			building_t building{ };
			building.m_kind = change.m_kind;
			building.m_name = std::move( name );
			buildings.push_back( std::move( building ) );

			return buildings.back( );
		}
	}

	std::vector< gate_t > gates_from( const std::vector< gate_change_t >& changes ) {
		std::vector< gate_t >                    gates;
		std::vector< building_t >                buildings;
		std::unordered_map< std::int32_t, bool > door_open;  // each door entity's

		for( const gate_change_t& change : changes ) {
			const effect_t effect   = effect_of( change, door_open[ change.m_entity ] );
			building_t&    building = building_of( buildings, change );

			// a portal placed again elsewhere: the last place closes.
			if( building.m_open && ( effect.m_closes || change.m_kind == gate_kind_t::portal ) ) {
				gates[ building.m_gate ].m_close = change.m_tick;
				building.m_open                  = false;
			}

			// it doesn't open: maybe another value it has while open.
			if( !effect.m_opens ) {
				if( building.m_open )
					add_value( gates[ building.m_gate ], change );

				continue;
			}

			// a new opening, unless another of its entities opened it.
			if( !building.m_open ) {
				building.m_gate  = gates.size( );
				building.m_open  = true;
				building.m_sum   = { };
				building.m_count = 0;
				gates.push_back( new_gate( change, building.m_name ) );
			}

			gate_t& gate = gates[ building.m_gate ];
			gate.m_seen  = static_cast< std::uint8_t >( gate.m_seen | change.m_seen );
			add_value( gate, change );
			add_origin( building, gate, change.m_position );
		}

		return gates;
	}
}

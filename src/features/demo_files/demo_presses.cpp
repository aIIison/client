#include "demo_presses.h"

#include "demo_gates.h"
#include "text.h"

#include <algorithm>
#include <cstring>
#include <memory>

// the buttons of a coop run going down and up, by the animations they play.
namespace p2sr::demos {
	namespace {
		struct reading_t {
			DemoEntities                   m_entities;
			PressTracker                   m_tracker;
			std::vector< press_change_t >* m_changes{ };  // where the results go
		};

		void on_prop( void* context, std::int32_t entity, const send_prop_t& prop, const prop_value_t& value ) {
			auto&       reading    = *static_cast< reading_t* >( context );
			const char* class_name = reading.m_entities.entity_class( entity );

			reading.m_tracker.prop( entity, class_name ? class_name : "", prop, value,
			                        reading.m_entities.from_baseline( ) );
		}

		void on_packet( void* context, std::int32_t tick ) {
			auto& reading = *static_cast< reading_t* >( context );
			reading.m_tracker.packet( tick, *reading.m_changes );
		}
	}

	bool press_kind( const char* class_name, const char* name, press_kind_t& kind ) noexcept {
		// a door is a gate, never a button.
		if( !name || names_door( name ) )
			return false;

		if( std::strcmp( class_name, "CPropFloorButton" ) == 0 )
			kind = press_kind_t::touch;
		else if( std::strcmp( class_name, "CBaseAnimating" ) == 0 || std::strcmp( class_name, "CDynamicProp" ) == 0 )
			kind = press_kind_t::use;
		else
			return false;

		return true;
	}

	// -- following the entities --

	void PressTracker::prop( std::int32_t index, const char* class_name, const send_prop_t& prop,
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

		// keep its name and what it plays.
		if( prop.m_name == "m_iName" )
			copy_text( entity.m_name, sizeof( entity.m_name ), value.m_text );
		else if( prop.m_name == "m_nSequence" ) {
			entity.m_pending = value.m_integer;
			entity.m_sent    = true;
		}
		else if( prop.m_name == "m_nNewSequenceParity" )
			entity.m_started = value.m_integer;
	}

	void PressTracker::packet( std::int32_t tick, std::vector< press_change_t >& changes ) {
		for( const std::int32_t index : m_in_packet ) {
			entity_t& entity = m_entities[ index ];
			take_animation( index, entity, tick, changes );

			// the next packet starts over.
			entity.m_started_before = entity.m_started;
			entity.m_sent           = false;
			entity.m_touched        = false;
			entity.m_seen           = true;
		}

		m_in_packet.clear( );
	}

	void PressTracker::take_animation( std::int32_t index, entity_t& entity, std::int32_t tick,
	                                   std::vector< press_change_t >& changes ) {
		// the first one seen is the one it rests in.
		if( entity.m_sent && !entity.m_known ) {
			entity.m_rest  = entity.m_pending;
			entity.m_known = true;
			return;
		}

		// away from that one it is down, and back in it up.
		const bool away = entity.m_pending != entity.m_rest;

		if( entity.m_sent && away != entity.m_down ) {
			entity.m_down = away;
			change( index, entity.m_down, tick, changes );
			return;
		}

		// down and up again since the last packet (or up and down)?
		if( pressed_between( entity ) ) {
			change( index, !entity.m_down, tick, changes );
			change( index, entity.m_down, tick, changes );
		}
	}

	// a floor button whose animation is the same, but was started twice.
	bool PressTracker::pressed_between( const entity_t& entity ) noexcept {
		if( std::strcmp( entity.m_class, "CPropFloorButton" ) != 0 || entity.m_started_before < 0 )
			return false;

		return ( ( entity.m_started - entity.m_started_before ) & 7 ) == 2;
	}

	void PressTracker::change( std::int32_t index, bool down, std::int32_t tick,
	                           std::vector< press_change_t >& changes ) {
		const entity_t& entity = m_entities[ index ];
		press_change_t  change{ };

		if( !press_kind( entity.m_class, entity.m_name, change.m_kind ) )
			return;

		change.m_tick   = tick;
		change.m_entity = index;
		change.m_down   = down;
		copy_text( change.m_name, sizeof( change.m_name ), entity.m_name );
		m_places.position( index, change.m_position );
		changes.push_back( change );
	}

	// -- a demo's presses --

	bool read_presses( const std::uint8_t* bytes, std::size_t size, std::vector< press_change_t >& changes ) {
		changes.clear( );

		auto reading       = std::make_unique< reading_t >( );
		reading->m_changes = &changes;
		reading->m_entities.follow( every_entity, &on_prop, reading.get( ) );

		const bool walked = walk_entity_packets( bytes, size, reading->m_entities, &on_packet, reading.get( ) );

		std::stable_sort(
		    changes.begin( ), changes.end( ),
		    []( const press_change_t& left, const press_change_t& right ) { return left.m_tick < right.m_tick; } );

		return walked;
	}
}

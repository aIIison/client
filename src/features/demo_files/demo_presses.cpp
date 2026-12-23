#include "demo_presses.h"

#include "demo_gates.h"
#include "text.h"

#include <algorithm>
#include <cstring>
#include <memory>

namespace p2sr::demos {
	namespace {
		struct reading_t {
			DemoEntities                   m_entities;
			PressTracker                   m_tracker;
			std::vector< press_change_t >* m_changes{ };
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

	void PressTracker::prop( std::int32_t index, const char* class_name, const send_prop_t& prop,
	                         const prop_value_t& value, bool from_baseline ) {
		entity_t& entity = m_entities[ index ];

		// another entity in the same index starts afresh.
		if( std::strcmp( entity.m_class, class_name ) != 0 ) {
			entity = { };
			m_places.forget( index );
			copy_text( entity.m_class, sizeof( entity.m_class ), class_name );
		}

		if( from_baseline && entity.m_seen )
			return;

		if( !entity.m_touched ) {
			entity.m_touched = true;
			m_in_packet.push_back( index );
		}

		if( m_places.take( index, prop, value ) )
			return;

		if( prop.m_name == "m_iName" )
			copy_text( entity.m_name, sizeof( entity.m_name ), value.m_text );
		else if( prop.m_name == "m_nSequence" ) {
			entity.m_pending = value.m_integer;
			entity.m_sent    = true;
		} else if( prop.m_name == "m_nNewSequenceParity" )
			entity.m_started = value.m_integer;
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

	void PressTracker::packet( std::int32_t tick, std::vector< press_change_t >& changes ) {
		for( const std::int32_t index : m_in_packet ) {
			entity_t& entity = m_entities[ index ];

			if( entity.m_sent && !entity.m_known ) {
				entity.m_rest  = entity.m_pending;
				entity.m_known = true;
			} else if( entity.m_sent && ( entity.m_pending != entity.m_rest ) != entity.m_down ) {
				entity.m_down = !entity.m_down;
				change( index, entity.m_down, tick, changes );
			} else if( std::strcmp( entity.m_class, "CPropFloorButton" ) == 0 && entity.m_started_before >= 0 &&
			           ( ( entity.m_started - entity.m_started_before ) & 7 ) == 2 ) {
				// down and up again since the last packet (or up and down): its
				// animation is the same, but was started twice.
				change( index, !entity.m_down, tick, changes );
				change( index, entity.m_down, tick, changes );
			}
			entity.m_started_before = entity.m_started;
			entity.m_sent           = false;
			entity.m_touched        = false;
			entity.m_seen           = true;
		}

		m_in_packet.clear( );
	}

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

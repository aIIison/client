#include "demo_lasers.h"

#include "text.h"

#include <cstring>
#include <memory>

// when each laser's beam moved in a demo, which is when it thought.
namespace p2sr::demos {
	namespace {
		constexpr std::size_t max_entities{ handle_index_mask + 1 };

		struct laser_t {
			bool m_laser{ };
			bool m_seen{ };  // in an earlier packet
			char m_name[ 96 ]{ };

			// its beam's end, whether that was sent before, and whether this packet moved it.
			vector_t m_end{ };
			bool     m_known{ };
			bool     m_moved{ };
		};

		struct reading_t {
			DemoEntities                   m_entities;
			laser_t                        m_lasers[ max_entities ]{ };
			std::vector< laser_strike_t >* m_out{ };
			std::int32_t                   m_last{ -1 };  // the tick of the packet before
		};

		bool differ( const vector_t& one, const vector_t& other ) noexcept {
			return one.m_x != other.m_x || one.m_y != other.m_y || one.m_z != other.m_z;
		}

		void on_prop( void* context, std::int32_t index, const send_prop_t& prop, const prop_value_t& value ) {
			auto& reading = *static_cast< reading_t* >( context );

			if( index < 0 || static_cast< std::size_t >( index ) >= max_entities )
				return;

			// is it a laser?
			const char* name  = reading.m_entities.entity_class( index );
			laser_t&    laser = reading.m_lasers[ index ];

			laser.m_laser = name && std::strcmp( name, "CPortalLaser" ) == 0;

			if( !laser.m_laser )
				return;

			// a baseline is stale for one seen before.
			const bool baseline = reading.m_entities.from_baseline( );

			if( laser.m_seen && baseline )
				return;

			// a map's laser has its name in its baseline.
			if( prop.m_name == "m_iName" ) {
				copy_text( laser.m_name, value.m_text );
				return;
			}

			// the baseline's end isn't where its beam was.
			if( prop.m_name != "m_vEndPoint" || baseline )
				return;

			laser.m_moved = laser.m_known && differ( value.m_vector, laser.m_end );
			laser.m_known = true;
			laser.m_end   = value.m_vector;
		}

		void on_packet( void* context, std::int32_t tick ) {
			auto& reading = *static_cast< reading_t* >( context );

			// only a packet right after the one before has the think's own tick.
			const bool next_tick = tick >= 0 && tick == reading.m_last + 1;

			for( std::size_t index = 0; index < max_entities; ++index ) {
				laser_t& laser = reading.m_lasers[ index ];

				if( !laser.m_laser )
					continue;

				if( laser.m_moved && next_tick ) {
					laser_strike_t strike{ };
					strike.m_tick   = tick;
					strike.m_entity = static_cast< std::int32_t >( index );
					strike.m_end    = laser.m_end;
					copy_text( strike.m_name, laser.m_name );

					reading.m_out->push_back( strike );
				}

				laser.m_moved = false;
				laser.m_seen  = true;
			}

			reading.m_last = tick;
		}
	}

	bool read_laser_strikes( const std::uint8_t* bytes, std::size_t size, std::vector< laser_strike_t >& out ) {
		out.clear( );

		auto reading   = std::make_unique< reading_t >( );
		reading->m_out = &out;
		reading->m_entities.follow( every_entity, &on_prop, reading.get( ) );

		return walk_entity_packets( bytes, size, reading->m_entities, &on_packet, reading.get( ) );
	}
}

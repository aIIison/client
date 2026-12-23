#include "demo_lasers.h"

#include "text.h"

#include <cstring>
#include <memory>

namespace p2sr::demos {
	namespace {
		constexpr std::size_t max_entities{ handle_index_mask + 1 };

		struct laser_t {
			bool     m_laser{ };
			bool     m_seen{ };   // in an earlier packet
			bool     m_known{ };  // its end was sent before
			bool     m_moved{ };  // by this packet
			vector_t m_end{ };
			char     m_name[ 96 ]{ };
		};

		struct reading_t {
			DemoEntities                   m_entities;
			laser_t                        m_lasers[ max_entities ]{ };
			std::vector< laser_strike_t >* m_out{ };
			std::int32_t                   m_last{ -1 };  // the tick of the packet before
		};

		void on_prop( void* context, std::int32_t index, const send_prop_t& prop, const prop_value_t& value ) {
			auto& reading = *static_cast< reading_t* >( context );

			if( index < 0 || static_cast< std::size_t >( index ) >= max_entities )
				return;

			const char* name  = reading.m_entities.entity_class( index );
			laser_t&    laser = reading.m_lasers[ index ];

			laser.m_laser = name && std::strcmp( name, "CPortalLaser" ) == 0;

			if( !laser.m_laser || ( laser.m_seen && reading.m_entities.from_baseline( ) ) )
				return;

			// a map's laser has its name in its baseline; the baseline's end
			// isn't where its beam was.
			if( prop.m_name == "m_iName" ) {
				copy_text( laser.m_name, value.m_text );
			} else if( prop.m_name == "m_vEndPoint" && !reading.m_entities.from_baseline( ) ) {
				const vector_t& end = value.m_vector;
				laser.m_moved       = laser.m_known && ( end.m_x != laser.m_end.m_x || end.m_y != laser.m_end.m_y ||
                                                   end.m_z != laser.m_end.m_z );
				laser.m_known       = true;
				laser.m_end         = end;
			}
		}

		void on_packet( void* context, std::int32_t tick ) {
			auto& reading = *static_cast< reading_t* >( context );

			for( std::size_t index = 0; index < max_entities; ++index ) {
				laser_t& laser = reading.m_lasers[ index ];

				if( !laser.m_laser )
					continue;

				if( laser.m_moved && tick >= 0 && tick == reading.m_last + 1 ) {
					laser_strike_t strike{ tick, static_cast< std::int32_t >( index ), laser.m_end, {} };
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

#include "demo_carriers.h"

#include "demo_entities.h"

#include <algorithm>
#include <cstring>
#include <iterator>
#include <memory>

namespace p2sr::demos {
	namespace {
		enum class class_t : std::uint8_t {
			other,
			player,
			wall,  // CProjectedWallEntity
			beam,  // CProjectedTractorBeamEntity
		};

		struct entity_t {
			class_t        m_class{ };
			bool           m_seen{ };  // in an earlier packet: a baseline doesn't override what it sent
			bool           m_in_view{ };
			std::int32_t   m_owner{ -1 };
			std::int32_t   m_source{ -1 };
			std::int32_t   m_trigger{ -1 };  // a beam's m_hTractorBeamTrigger
			std::int32_t   m_ground{ -1 };   // a player's
			std::int32_t   m_funnel{ -1 };   // a player's m_hTractorBeam
			vector_t       m_mins{ };        // a wall's box in the world
			vector_t       m_maxs{ };
			std::ptrdiff_t m_box{ -1 };  // its box going on, an index into the boxes
		};

		constexpr std::size_t max_entities{ handle_index_mask + 1 };

		struct reading_t {
			DemoEntities                  m_entities;
			entity_t                      m_states[ max_entities ]{ };
			std::vector< carrier_use_t >* m_out{ };
			std::vector< bridge_box_t >*  m_boxes{ };
			std::vector< std::int32_t >
			               m_gone;  // boxes of walls that left the view in this packet, indices into m_boxes
			std::ptrdiff_t m_open[ 2 ]{ -1, -1 };  // each robot's use going on, an index into m_out
		};

		std::int32_t handle_entity( const prop_value_t& value ) noexcept {
			return static_cast< std::uint64_t >( value.m_integer ) == no_handle
			           ? -1
			           : static_cast< std::int32_t >( value.m_integer & handle_index_mask );
		}

		bool same_place( const vector_t& one, const vector_t& other ) noexcept {
			return one.m_x == other.m_x && one.m_y == other.m_y && one.m_z == other.m_z;
		}

		class_t class_of( const char* name ) noexcept {
			if( !name )
				return class_t::other;

			if( std::strcmp( name, "CPortal_Player" ) == 0 )
				return class_t::player;

			if( std::strcmp( name, "CProjectedWallEntity" ) == 0 )
				return class_t::wall;

			if( std::strcmp( name, "CProjectedTractorBeamEntity" ) == 0 )
				return class_t::beam;

			return class_t::other;
		}

		void on_prop( void* context, std::int32_t index, const send_prop_t& prop, const prop_value_t& value ) {
			auto& reading = *static_cast< reading_t* >( context );

			if( index < 0 || static_cast< std::size_t >( index ) >= max_entities )
				return;

			entity_t& entity = reading.m_states[ index ];
			entity.m_class   = class_of( reading.m_entities.entity_class( index ) );

			if( entity.m_class == class_t::other )
				return;

			entity.m_in_view = true;

			if( entity.m_seen && reading.m_entities.from_baseline( ) )
				return;

			const char* name = prop.m_name.c_str( );

			if( std::strcmp( name, "m_hOwnerEntity" ) == 0 )
				entity.m_owner = handle_entity( value );
			else if( std::strcmp( name, "m_hSourcePortal" ) == 0 )
				entity.m_source = handle_entity( value );
			else if( std::strcmp( name, "m_hTractorBeamTrigger" ) == 0 )
				entity.m_trigger = handle_entity( value );
			else if( std::strcmp( name, "m_hGroundEntity" ) == 0 )
				entity.m_ground = handle_entity( value );
			else if( std::strcmp( name, "m_hTractorBeam" ) == 0 )
				entity.m_funnel = handle_entity( value );
			else if( std::strcmp( name, "m_vWorldSpace_WallMins" ) == 0 )
				entity.m_mins = value.m_vector;
			else if( std::strcmp( name, "m_vWorldSpace_WallMaxs" ) == 0 )
				entity.m_maxs = value.m_vector;
		}

		void on_leave( void* context, std::int32_t index, bool deleted ) {
			auto& reading = *static_cast< reading_t* >( context );

			if( index < 0 || static_cast< std::size_t >( index ) >= max_entities )
				return;

			entity_t& entity = reading.m_states[ index ];
			entity.m_in_view = false;

			if( entity.m_box >= 0 )
				reading.m_gone.push_back( static_cast< std::int32_t >( entity.m_box ) );

			entity.m_box = -1;

			if( deleted )
				entity = { };
		}

		void use_stretch( const reading_t& reading, carrier_kind_t kind, std::int32_t projected,
		                  carrier_use_t& use ) noexcept {
			const entity_t& stretch = reading.m_states[ projected ];
			use.m_kind              = kind;
			use.m_projected         = projected;
			use.m_projector         = stretch.m_owner;
			use.m_source            = stretch.m_source;
		}

		// what a robot uses now: a bridge it stands on, else the funnel it
		// rides; false for neither.
		bool using_now( const reading_t& reading, const entity_t& player, carrier_use_t& use ) noexcept {
			if( player.m_ground >= 0 && reading.m_states[ player.m_ground ].m_class == class_t::wall ) {
				use_stretch( reading, carrier_kind_t::bridge, player.m_ground, use );
				return true;
			}

			for( std::size_t index = 0; player.m_funnel >= 0 && index < max_entities; ++index ) {
				const entity_t& one = reading.m_states[ index ];

				if( one.m_class == class_t::beam && one.m_trigger == player.m_funnel ) {
					use_stretch( reading, carrier_kind_t::funnel, static_cast< std::int32_t >( index ), use );
					return true;
				}
			}

			return false;
		}

		// a bridge's box after a packet: a new stretch when it or its source changed.
		void take_box( reading_t& reading, std::int32_t index, std::int32_t tick ) {
			entity_t&                    wall  = reading.m_states[ index ];
			std::vector< bridge_box_t >& boxes = *reading.m_boxes;

			if( wall.m_box >= 0 ) {
				bridge_box_t& was = boxes[ static_cast< std::size_t >( wall.m_box ) ];

				if( was.m_source == wall.m_source && same_place( was.m_mins, wall.m_mins ) &&
				    same_place( was.m_maxs, wall.m_maxs ) )
					return;

				was.m_until = tick;
			}

			wall.m_box = static_cast< std::ptrdiff_t >( boxes.size( ) );
			boxes.push_back( { tick, -1, index, wall.m_source, wall.m_mins, wall.m_maxs } );
		}

		void on_packet( void* context, std::int32_t tick ) {
			auto& reading = *static_cast< reading_t* >( context );

			for( std::size_t index = 0; index < max_entities; ++index ) {
				if( reading.m_states[ index ].m_class != class_t::other )
					reading.m_states[ index ].m_seen = true;
			}

			if( tick < 0 )
				return;

			for( const std::int32_t gone : reading.m_gone )
				( *reading.m_boxes )[ static_cast< std::size_t >( gone ) ].m_until = tick;

			reading.m_gone.clear( );

			for( std::size_t index = 0; index < max_entities; ++index ) {
				if( reading.m_states[ index ].m_class == class_t::wall && reading.m_states[ index ].m_in_view )
					take_box( reading, static_cast< std::int32_t >( index ), tick );
			}

			std::vector< carrier_use_t >& out = *reading.m_out;

			for( std::int32_t player = 1; player <= 2; ++player ) {
				const entity_t& robot = reading.m_states[ player ];
				std::ptrdiff_t& open  = reading.m_open[ player - 1 ];
				carrier_use_t   now{ tick, -1, player, carrier_kind_t::bridge, -1, -1, -1 };
				const bool      uses = robot.m_in_view && using_now( reading, robot, now );

				if( open >= 0 ) {
					const carrier_use_t& was = out[ static_cast< std::size_t >( open ) ];

					if( uses && was.m_kind == now.m_kind && was.m_projected == now.m_projected &&
					    was.m_source == now.m_source )
						continue;

					out[ static_cast< std::size_t >( open ) ].m_until = tick;
					open                                              = -1;
				}

				if( uses ) {
					open = static_cast< std::ptrdiff_t >( out.size( ) );
					out.push_back( now );
				}
			}
		}
	}

	bool read_carriers( const std::uint8_t* bytes, std::size_t size, std::vector< carrier_use_t >& out,
	                    std::vector< bridge_box_t >& boxes ) {
		out.clear( );
		boxes.clear( );

		auto reading     = std::make_unique< reading_t >( );
		reading->m_out   = &out;
		reading->m_boxes = &boxes;
		reading->m_entities.follow( every_entity, &on_prop, reading.get( ) );
		reading->m_entities.on_leave( &on_leave );

		return walk_entity_packets( bytes, size, reading->m_entities, &on_packet, reading.get( ) );
	}

	void take_carriers( std::vector< carrier_use_t >& uses, const std::vector< carrier_use_t >& other,
	                    std::int32_t player ) {
		uses.erase( std::remove_if( uses.begin( ), uses.end( ),
		                            [ player ]( const carrier_use_t& use ) { return use.m_player == player; } ),
		            uses.end( ) );
		std::copy_if( other.begin( ), other.end( ), std::back_inserter( uses ),
		              [ player ]( const carrier_use_t& use ) { return use.m_player == player; } );
		std::stable_sort( uses.begin( ), uses.end( ), []( const carrier_use_t& left, const carrier_use_t& right ) {
			return left.m_tick < right.m_tick;
		} );
	}

	const char* carrier_kind_name( carrier_kind_t kind ) noexcept {
		return kind == carrier_kind_t::bridge ? "bridge" : "funnel";
	}
}

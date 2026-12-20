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
			class_t      m_class{ };
			bool         m_seen{ };     // in an earlier packet: a baseline doesn't override what it sent
			bool         m_in_view{ };  // a player's
			std::int32_t m_owner{ -1 };
			std::int32_t m_source{ -1 };
			std::int32_t m_trigger{ -1 };  // a beam's m_hTractorBeamTrigger
			std::int32_t m_ground{ -1 };   // a player's
			std::int32_t m_funnel{ -1 };   // a player's m_hTractorBeam
		};

		constexpr std::size_t max_entities{ handle_index_mask + 1 };

		struct reading_t {
			DemoEntities                  m_entities;
			entity_t                      m_states[ max_entities ]{ };
			std::vector< carrier_use_t >* m_out{ };
			std::ptrdiff_t                m_open[ 2 ]{ -1, -1 };  // each robot's use going on, an index into m_out
		};

		std::int32_t handle_entity( const prop_value_t& value ) noexcept {
			return static_cast< std::uint64_t >( value.m_integer ) == no_handle ? -1 : static_cast< std::int32_t >( value.m_integer & handle_index_mask );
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
			if( entity.m_class == class_t::other || ( entity.m_seen && reading.m_entities.from_baseline( ) ) )
				return;
			if( entity.m_class == class_t::player )
				entity.m_in_view = true;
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
		}

		void on_leave( void* context, std::int32_t index, bool deleted ) {
			auto& reading = *static_cast< reading_t* >( context );
			if( index < 0 || static_cast< std::size_t >( index ) >= max_entities )
				return;
			entity_t& entity = reading.m_states[ index ];
			entity.m_in_view = false;
			if( deleted )
				entity = { };
		}

		// what a robot uses now: a bridge it stands on, else the funnel it
		// rides; false for neither.
		bool using_now( const reading_t& reading, const entity_t& player, carrier_use_t& use ) noexcept {
			const auto take = [ & ]( carrier_kind_t kind, std::int32_t projected ) {
				const entity_t& stretch = reading.m_states[ projected ];
				use.m_kind              = kind;
				use.m_projected         = projected;
				use.m_projector         = stretch.m_owner;
				use.m_source            = stretch.m_source;
				return true;
			};
			if( player.m_ground >= 0 && reading.m_states[ player.m_ground ].m_class == class_t::wall )
				return take( carrier_kind_t::bridge, player.m_ground );
			for( std::size_t index = 0; player.m_funnel >= 0 && index < max_entities; ++index ) {
				const entity_t& one = reading.m_states[ index ];
				if( one.m_class == class_t::beam && one.m_trigger == player.m_funnel )
					return take( carrier_kind_t::funnel, static_cast< std::int32_t >( index ) );
			}
			return false;
		}

		void on_packet( void* context, std::int32_t tick ) {
			auto& reading = *static_cast< reading_t* >( context );
			for( std::size_t index = 0; index < max_entities; ++index ) {
				if( reading.m_states[ index ].m_class != class_t::other )
					reading.m_states[ index ].m_seen = true;
			}
			if( tick < 0 )
				return;
			std::vector< carrier_use_t >& out = *reading.m_out;
			for( std::int32_t player = 1; player <= 2; ++player ) {
				const entity_t& robot = reading.m_states[ player ];
				std::ptrdiff_t& open  = reading.m_open[ player - 1 ];
				carrier_use_t   now{ tick, -1, player, carrier_kind_t::bridge, -1, -1, -1 };
				const bool      uses = robot.m_in_view && using_now( reading, robot, now );
				if( open >= 0 ) {
					const carrier_use_t& was = out[ static_cast< std::size_t >( open ) ];
					if( uses && was.m_kind == now.m_kind && was.m_projected == now.m_projected && was.m_source == now.m_source )
						continue;
					out[ static_cast< std::size_t >( open ) ].m_until = tick;
					open                                               = -1;
				}
				if( uses ) {
					open = static_cast< std::ptrdiff_t >( out.size( ) );
					out.push_back( now );
				}
			}
		}
	}

	bool read_carriers( const std::uint8_t* bytes, std::size_t size, std::vector< carrier_use_t >& out ) {
		out.clear( );
		auto reading   = std::make_unique< reading_t >( );
		reading->m_out = &out;
		reading->m_entities.follow( every_entity, &on_prop, reading.get( ) );
		reading->m_entities.on_leave( &on_leave );
		return walk_entity_packets( bytes, size, reading->m_entities, &on_packet, reading.get( ) );
	}

	void take_carriers( std::vector< carrier_use_t >& uses, const std::vector< carrier_use_t >& other, std::int32_t player ) {
		uses.erase( std::remove_if( uses.begin( ), uses.end( ),
		                            [ player ]( const carrier_use_t& use ) {
			                            return use.m_player == player;
		                            } ),
		            uses.end( ) );
		std::copy_if( other.begin( ), other.end( ), std::back_inserter( uses ), [ player ]( const carrier_use_t& use ) {
			return use.m_player == player;
		} );
		std::stable_sort( uses.begin( ), uses.end( ), []( const carrier_use_t& left, const carrier_use_t& right ) {
			return left.m_tick < right.m_tick;
		} );
	}

	const char* carrier_kind_name( carrier_kind_t kind ) noexcept {
		return kind == carrier_kind_t::bridge ? "bridge" : "funnel";
	}
}

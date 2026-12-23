#include "demo_carriers.h"

#include "demo_entities.h"

#include <algorithm>
#include <cstring>
#include <iterator>
#include <memory>

// which light bridge or funnel each robot used, packet by packet, and where the bridges were.
namespace p2sr::demos {
	namespace {
		constexpr std::size_t max_entities{ handle_index_mask + 1 };

		enum class class_t : std::uint8_t {
			other,
			player,
			wall,  // CProjectedWallEntity
			beam,  // CProjectedTractorBeamEntity
		};

		struct entity_t {
			class_t m_class{ };
			bool    m_seen{ };  // in an earlier packet: a baseline doesn't override what it sent
			bool    m_in_view{ };

			// a projected stretch's projector, the portal it comes out of, and a beam's m_hTractorBeamTrigger.
			std::int32_t m_owner{ -1 };
			std::int32_t m_source{ -1 };
			std::int32_t m_trigger{ -1 };

			// a player's: what it stands on, and its m_hTractorBeam.
			std::int32_t m_ground{ -1 };
			std::int32_t m_funnel{ -1 };

			// a wall's box in the world, and the one of the boxes going on.
			vector_t       m_mins{ };
			vector_t       m_maxs{ };
			std::ptrdiff_t m_box{ -1 };
		};

		struct reading_t {
			DemoEntities m_entities;
			entity_t     m_states[ max_entities ]{ };

			// where the results go.
			std::vector< carrier_use_t >* m_uses{ };
			std::vector< bridge_box_t >*  m_boxes{ };

			// the boxes of walls that left the view in this packet.
			std::vector< std::size_t > m_gone;

			// each robot's use going on, an index into m_uses; -1 for none.
			std::ptrdiff_t m_open[ 2 ]{ -1, -1 };
		};

		// -- what the packets send --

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

			// is it one of ours?
			entity_t& entity = reading.m_states[ index ];
			entity.m_class   = class_of( reading.m_entities.entity_class( index ) );

			if( entity.m_class == class_t::other )
				return;

			entity.m_in_view = true;

			if( entity.m_seen && reading.m_entities.from_baseline( ) )
				return;

			// keep what it says.
			const char* name = prop.m_name.c_str( );

			if( std::strcmp( name, "m_hOwnerEntity" ) == 0 )
				entity.m_owner = handle_index( value );
			else if( std::strcmp( name, "m_hSourcePortal" ) == 0 )
				entity.m_source = handle_index( value );
			else if( std::strcmp( name, "m_hTractorBeamTrigger" ) == 0 )
				entity.m_trigger = handle_index( value );
			else if( std::strcmp( name, "m_hGroundEntity" ) == 0 )
				entity.m_ground = handle_index( value );
			else if( std::strcmp( name, "m_hTractorBeam" ) == 0 )
				entity.m_funnel = handle_index( value );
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

			// its box ends with this packet, whose tick isn't known yet.
			if( entity.m_box >= 0 )
				reading.m_gone.push_back( static_cast< std::size_t >( entity.m_box ) );

			entity.m_box = -1;

			if( deleted )
				entity = { };
		}

		// -- the bridges' boxes --

		bool same_place( const vector_t& one, const vector_t& other ) noexcept {
			return one.m_x == other.m_x && one.m_y == other.m_y && one.m_z == other.m_z;
		}

		// a bridge's box after a packet: a new stretch when it or its source changed.
		void take_box( reading_t& reading, std::int32_t index, std::int32_t tick ) {
			entity_t&                    wall  = reading.m_states[ index ];
			std::vector< bridge_box_t >& boxes = *reading.m_boxes;

			// is it still the one it had?
			if( wall.m_box >= 0 ) {
				bridge_box_t& was = boxes[ static_cast< std::size_t >( wall.m_box ) ];

				if( was.m_source == wall.m_source && same_place( was.m_mins, wall.m_mins ) &&
				    same_place( was.m_maxs, wall.m_maxs ) )
					return;

				was.m_until = tick;
			}

			bridge_box_t box{ };
			box.m_tick      = tick;
			box.m_until     = -1;
			box.m_projected = index;
			box.m_source    = wall.m_source;
			box.m_mins      = wall.m_mins;
			box.m_maxs      = wall.m_maxs;

			wall.m_box = static_cast< std::ptrdiff_t >( boxes.size( ) );
			boxes.push_back( box );
		}

		void take_boxes( reading_t& reading, std::int32_t tick ) {
			// those that left the view end here.
			for( const std::size_t gone : reading.m_gone )
				( *reading.m_boxes )[ gone ].m_until = tick;

			reading.m_gone.clear( );

			for( std::size_t index = 0; index < max_entities; ++index ) {
				const entity_t& entity = reading.m_states[ index ];

				if( entity.m_class == class_t::wall && entity.m_in_view )
					take_box( reading, static_cast< std::int32_t >( index ), tick );
			}
		}

		// -- the robots' uses --

		void use_stretch( const reading_t& reading, carrier_kind_t kind, std::int32_t projected,
		                  carrier_use_t& use ) noexcept {
			const entity_t& stretch = reading.m_states[ projected ];

			use.m_kind      = kind;
			use.m_projected = projected;
			use.m_projector = stretch.m_owner;
			use.m_source    = stretch.m_source;
		}

		// what a robot uses now: a bridge it stands on, else the funnel it
		// rides; false for neither.
		bool using_now( const reading_t& reading, const entity_t& player, carrier_use_t& use ) noexcept {
			if( player.m_ground >= 0 && reading.m_states[ player.m_ground ].m_class == class_t::wall ) {
				use_stretch( reading, carrier_kind_t::bridge, player.m_ground, use );
				return true;
			}

			if( player.m_funnel < 0 )
				return false;

			// which beam has the trigger it is in?
			for( std::size_t index = 0; index < max_entities; ++index ) {
				const entity_t& one = reading.m_states[ index ];

				if( one.m_class != class_t::beam || one.m_trigger != player.m_funnel )
					continue;

				use_stretch( reading, carrier_kind_t::funnel, static_cast< std::int32_t >( index ), use );
				return true;
			}

			return false;
		}

		bool same_stretch( const carrier_use_t& one, const carrier_use_t& other ) noexcept {
			return one.m_kind == other.m_kind && one.m_projected == other.m_projected && one.m_source == other.m_source;
		}

		// what a robot uses after a packet: its use goes on, ends or starts.
		void take_use( reading_t& reading, std::int32_t player, std::int32_t tick ) {
			std::vector< carrier_use_t >& uses  = *reading.m_uses;
			const entity_t&               robot = reading.m_states[ player ];
			std::ptrdiff_t&               open  = reading.m_open[ player - 1 ];

			carrier_use_t now{ };
			now.m_tick   = tick;
			now.m_until  = -1;
			now.m_player = player;

			const bool uses_one = robot.m_in_view && using_now( reading, robot, now );

			// does the one before go on?
			if( open >= 0 ) {
				carrier_use_t& was = uses[ static_cast< std::size_t >( open ) ];

				if( uses_one && same_stretch( was, now ) )
					return;

				was.m_until = tick;
				open        = -1;
			}

			if( !uses_one )
				return;

			open = static_cast< std::ptrdiff_t >( uses.size( ) );
			uses.push_back( now );
		}

		// -- after a packet --

		void on_packet( void* context, std::int32_t tick ) {
			auto& reading = *static_cast< reading_t* >( context );

			for( entity_t& entity : reading.m_states ) {
				if( entity.m_class != class_t::other )
					entity.m_seen = true;
			}

			// before the first tick there is no time to put them on.
			if( tick < 0 )
				return;

			take_boxes( reading, tick );

			for( std::int32_t player = 1; player <= 2; ++player )
				take_use( reading, player, tick );
		}
	}

	bool read_carriers( const std::uint8_t* bytes, std::size_t size, std::vector< carrier_use_t >& out,
	                    std::vector< bridge_box_t >& boxes ) {
		out.clear( );
		boxes.clear( );

		auto reading     = std::make_unique< reading_t >( );
		reading->m_uses  = &out;
		reading->m_boxes = &boxes;
		reading->m_entities.follow( every_entity, &on_prop, reading.get( ) );
		reading->m_entities.on_leave( &on_leave );

		return walk_entity_packets( bytes, size, reading->m_entities, &on_packet, reading.get( ) );
	}

	void take_carriers( std::vector< carrier_use_t >& uses, const std::vector< carrier_use_t >& other,
	                    std::int32_t player ) {
		const auto theirs = [ player ]( const carrier_use_t& use ) { return use.m_player == player; };

		const auto sooner = []( const carrier_use_t& left, const carrier_use_t& right ) {
			return left.m_tick < right.m_tick;
		};

		// theirs from here go, those of the other demo come, all by tick.
		uses.erase( std::remove_if( uses.begin( ), uses.end( ), theirs ), uses.end( ) );
		std::copy_if( other.begin( ), other.end( ), std::back_inserter( uses ), theirs );
		std::stable_sort( uses.begin( ), uses.end( ), sooner );
	}

	const char* carrier_kind_name( carrier_kind_t kind ) noexcept {
		return kind == carrier_kind_t::bridge ? "bridge" : "funnel";
	}
}

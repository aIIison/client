#include "replay.h"

#include "console.h"
#include "live_read.h"
#include "text.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <vector>

// which of our game's entities are the run's: looked up at a level's start and
// after a savestate load. what can't be read in this game is never waited for.
namespace p2sr::recorded_partner {
	namespace {
		// does its check read an entity of ours?
		bool reads_entity( const link_t& link ) noexcept {
			const bool named = link.m_gates[ 0 ].m_name[ 0 ] != '\0';

			switch( link.m_kind ) {
			// a gate link reads the gate's own.
			case link_kind_t::gate:
				return true;

			// a press of twin levers the runner's lever.
			case link_kind_t::press:
				return link.m_reach < 0.0f && named;

			// a gel link its source's sprayer.
			case link_kind_t::gel:
				return link.m_source.m_name[ 0 ] != '\0';

			case link_kind_t::portal:
			case link_kind_t::object:
				break;
			}

			return false;
		}

		// the gate whose entity it reads.
		const demos::gate_t& read_gate( const link_t& link ) noexcept {
			return link.m_kind == link_kind_t::gel ? link.m_source : link.m_gates[ 0 ];
		}
	}

	// -- the ties and links --

	void Replay::look_up( bool keep_rest ) {
		m_game.m_portals[ 0 ][ 0 ] = -2;
		m_game.m_portals[ 0 ][ 1 ] = -2;
		m_game.m_portals[ 1 ][ 0 ] = -2;
		m_game.m_portals[ 1 ][ 1 ] = -2;
		m_game.m_funnel_ridden     = -1;
		m_game.m_funnel_stretch    = -1;

		// a tie whose touch the game doesn't tell keeps nothing.
		for( std::size_t index = 0; index < m_demo.m_ties.size( ); ++index ) {
			const tie_t& tie = m_demo.m_ties[ index ];

			if( m_tie_states[ index ].m_over || readable( tie ) )
				continue;

			m_tie_states[ index ].m_over = true;
			console_detail( "[p2sr] %s: the runner's touch of its %s at run tick %d can't be read in this game, so it "
			                "keeps nothing for them: no %s\n",
			                m_name, thing_kind_name( tie.m_touch.m_kind ), tie.m_touch.m_first,
			                touch_field( tie.m_touch.m_kind ) );
		}

		// a savestate keeps what the buttons rest in.
		if( !keep_rest )
			look_up_buttons( );

		m_game.m_lasers.assign( m_demo.m_strikes.size( ), { } );

		// a gate it holds open for the runner, to tell whether it still is.
		for( std::size_t index = 0; m_recovers && index < m_demo.m_uses.size( ); ++index ) {
			const touch_t& touch = m_demo.m_uses[ index ].m_touch;

			if( touch.m_kind == thing_kind_t::gate && touch.m_gates[ 0 ].m_kind != demos::gate_kind_t::mover )
				find_ours( m_game.m_use_live[ index ], touch.m_gates[ 0 ].m_entity, opener_name( m_demo, touch.m_gates[ 0 ] ),
				           keep_rest );
		}

		// nor is a link that can't be read waited for.
		for( std::size_t index = 0; index < m_demo.m_links.size( ); ++index ) {
			const link_t&     link = m_demo.m_links[ index ];
			link_live_t&      live = m_game.m_live[ index ];
			const char* const why  = why_unreadable( link, live.m_entity, keep_rest );

			live.m_unreadable = why != nullptr;

			if( !why )
				continue;

			console_detail( "[p2sr] %s: its %s link at track tick %d (%s) can't be read in this game, so it isn't "
			                "waited for: %s\n",
			                m_name, link_kind_name( link.m_kind ), link.m_block, link_name( link ), why );
		}
	}

	bool Replay::readable( const tie_t& tie ) {
		const char* const field = touch_field( tie.m_touch.m_kind );

		// only a keep needs it, and only for a touch a field tells.
		if( tie.m_kind != tie_kind_t::keep || !field )
			return true;

		if( !m_sources.m_field )
			return false;

		// without a runner in the game yet, nothing says that it can't be.
		const std::int32_t runner = 2 - m_slot;
		server_entity_t    found{ };
		std::int64_t       value{ };

		return !read_entity( m_sources, runner, found ) || read_field( m_sources, runner, field, value );
	}

	const char* Replay::why_unreadable( const link_t& link, watched_t& ours, bool keep_rest ) {
		const demos::gate_t& gate = read_gate( link );
		std::int32_t         power{ };

		if( link.m_kind == link_kind_t::gel &&
		    ( !m_sources.m_paint || !m_sources.m_paint( m_sources.m_context, link.m_place, power ) ) )
			return "the game's gel can't be read";

		// a press that is heard needs a name to hear.
		const bool heard = link.m_kind == link_kind_t::press && link.m_reach < 0.0f && !gate.m_name[ 0 ];

		if( heard && !link.m_target[ 0 ] )
			return "its press group's logic has no name to hear";

		// has our game the entity it reads?
		if( !reads_entity( link ) )
			return nullptr;

		if( !m_sources.m_entity )
			return "the game's entities can't be read";

		find_ours( ours, gate.m_entity, opener_name( m_demo, gate ), keep_rest );

		if( ours.m_index < 0 )
			return "nothing of ours has its name";

		// and its field? a press's lever is watched instead.
		std::int64_t value{ };

		if( link.m_kind != link_kind_t::press &&
		    !read_field( m_sources, ours.m_index, field_name( gate.m_prop ), value ) )
			return "the game hasn't its field";

		return nullptr;
	}

	void Replay::find_ours( watched_t& ours, std::int32_t recorded, const char* name, bool keep_rest ) {
		const watched_t was = ours;
		ours                = { };

		// at the run's index, if that has the name, else by name.
		server_entity_t found{ };
		const bool      there = recorded > 0 && read_entity( m_sources, recorded, found );

		if( there && found.m_name && equal_without_case( found.m_name, name ) ) {
			ours.m_index      = recorded;
			ours.m_rest       = found.m_position;
			ours.m_rest_angle = found.m_angles;
		}
		else
			watch( ours, name, m_last_tick );

		// its rest is from the level's start.
		if( keep_rest && was.m_index >= 0 ) {
			ours.m_rest       = was.m_rest;
			ours.m_rest_angle = was.m_rest_angle;
		}
	}

	// -- the body's doors and moving parts --

	namespace {
		// a door whose model moves collides through entities of its own, one for
		// each bone and without a name: each with its owner.
		struct bone_part_t {
			std::int32_t m_entity;
			std::int32_t m_owner;
		};

		std::vector< bone_part_t > bone_parts( const replay_sources_t& sources ) {
			std::vector< bone_part_t > parts;
			server_entity_t            found{ };

			for( std::int32_t entity = 1; sources.m_entity && sources.m_field && entity < max_entity_index; ++entity ) {
				std::int64_t owner{ };

				if( read_entity( sources, entity, found ) && of_class( found, "phys_bone_follower" ) &&
				    read_field( sources, entity, "m_hOwnerEntity", owner ) )
					parts.push_back( { entity, static_cast< std::int32_t >( owner ) } );
			}

			return parts;
		}

		// adds the entities a door or moving part is made of: those of its name, and their bones.
		void add_entities( const replay_sources_t& sources, const demos::gate_t& gate,
		                   const std::vector< bone_part_t >& bones, std::vector< std::int32_t >& out ) {
			const std::size_t first = out.size( );
			server_entity_t   found{ };

			for( std::int32_t entity = 1; sources.m_entity && entity < max_entity_index; ++entity ) {
				if( read_entity( sources, entity, found ) && found.m_name && names_part( gate, found.m_name ) )
					out.push_back( entity );
			}

			const std::size_t named = out.size( );

			for( const bone_part_t& bone : bones ) {
				std::int32_t* const end = out.data( ) + named;

				if( std::find( out.data( ) + first, end, bone.m_owner ) != end )
					out.push_back( bone.m_entity );
			}
		}
	}

	const std::vector< body_entities_t >& Replay::gate_entities( ) const noexcept {
		return m_game.m_gate_entities;
	}

	void Replay::look_up_body( bool keep_rest ) {
		m_game.m_bridges_looked = -1;
		m_game.m_bridges.reserve( max_bridges );
		m_game.m_gate_indices.clear( );
		m_game.m_gate_entities.assign( m_demo.m_gates.size( ), { nullptr, 0 } );

		// the projectors.
		for( const demos::carrier_use_t& use : m_demo.m_carriers ) {
			const demos::gate_t* projector = gate_of( m_demo.m_gates, demos::gate_kind_t::projector, use.m_projector,
			                                          use.m_tick );

			if( !projector )
				continue;

			const auto index = static_cast< std::size_t >( projector - m_demo.m_gates.data( ) );
			find_ours( m_game.m_gate_live[ index ], projector->m_entity, projector->m_name, keep_rest );
		}

		// the doors and moving parts on its path, each with its entities.
		const std::vector< bone_part_t > bones = bone_parts( m_sources );
		std::vector< std::size_t >       first( m_demo.m_gates.size( ), 0 );

		for( const body_item_t& item : m_demo.m_items ) {
			if( item.m_state < 0 )
				continue;

			const demos::gate_change_t& change = state_of( m_demo, item );
			watched_t&                  ours   = m_game.m_change_live[ static_cast< std::size_t >( item.m_state ) ];

			find_ours( ours, change.m_entity, change.m_name, keep_rest );

			// after a loaded savestate, what it is already in is old enough.
			if( keep_rest && gate_open( change, 0 ) )
				ours.m_moved = ( std::numeric_limits< std::int32_t >::min )( ) / 2;

			const std::int32_t part = part_of( m_demo, item );

			if( part < 0 )
				continue;

			// each door once.
			const auto           index = static_cast< std::size_t >( part );
			const demos::gate_t& gate  = m_demo.m_gates[ index ];

			if( m_game.m_gate_entities[ index ].m_count > 0 )
				continue;

			first[ index ] = m_game.m_gate_indices.size( );
			add_entities( m_sources, gate, bones, m_game.m_gate_indices );
			m_game.m_gate_entities[ index ].m_count = m_game.m_gate_indices.size( ) - first[ index ];

			console_detail( "[p2sr] %s: %zu entities of ours are its %s %s\n", m_name, m_game.m_gate_entities[ index ].m_count,
			                demos::gate_kind_name( gate.m_kind ), gate.m_name );
		}

		// the list grows no more: its places can be pointed at.
		for( std::size_t index = 0; index < first.size( ); ++index )
			m_game.m_gate_entities[ index ].m_indices = m_game.m_gate_indices.data( ) + first[ index ];
	}
}

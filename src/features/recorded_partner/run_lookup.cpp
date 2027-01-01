#include "run_lookup.h"

#include "replay.h"
#include "text.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>

// looking things up in a run's recording and in its map.
namespace p2sr::recorded_partner {
	// -- a robot's way --

	const demos::track_moment_t* moment_at( const std::vector< demos::track_moment_t >& moments,
	                                        std::int32_t                                tick ) noexcept {
		auto at = std::upper_bound(
		    moments.begin( ), moments.end( ), tick,
		    []( std::int32_t wanted, const demos::track_moment_t& one ) { return wanted < one.m_tick; } );

		if( at == moments.begin( ) )
			return nullptr;

		--at;

		return tick - at->m_tick <= max_moment_gap ? &*at : nullptr;
	}

	bool trip( std::int32_t from_tick, const vector_t& from, std::int32_t to_tick, const vector_t& to ) noexcept {
		return to_tick > from_tick &&
		       apart( from, to ) * ticks_per_second >= fastest_player * static_cast< float >( to_tick - from_tick );
	}

	bool tripped( const demos::track_moment_t& from, const demos::track_moment_t& to ) noexcept {
		return to.m_trip || trip( from.m_tick, from.m_position, to.m_tick, to.m_position );
	}

	bool crouched_near( const std::vector< demos::runner_state_t >& runner, std::int32_t tick ) noexcept {
		for( std::int32_t near = tick - crouch_ticks; near <= tick + crouch_ticks; ++near ) {
			const demos::runner_state_t* state = demos::runner_at( runner, near );

			if( state && state->m_ducked )
				return true;
		}

		return false;
	}

	// -- the gates --

	const char* opener_name( const replay_demo_t& demo, const demos::gate_t& gate ) noexcept {
		for( const demos::gate_change_t& change : demo.m_gate_changes ) {
			if( change.m_tick == gate.m_open && change.m_entity == gate.m_entity )
				return change.m_name;
		}

		return gate.m_name;
	}

	const demos::gate_t* portal_near( const std::vector< demos::gate_t >& gates, std::int32_t owner, std::int32_t tick,
	                                  const vector_t& at ) noexcept {
		const demos::gate_t* nearest = nullptr;
		float                best    = gate_reach;

		for( const demos::gate_t& gate : gates ) {
			if( gate.m_kind != demos::gate_kind_t::portal || gate.m_owner != owner || !open_at( gate, tick ) )
				continue;

			const float away = apart( gate.m_position, at );

			if( away <= best ) {
				best    = away;
				nearest = &gate;
			}
		}

		return nearest;
	}

	const demos::gate_t* gate_of( const std::vector< demos::gate_t >& gates, demos::gate_kind_t kind,
	                              std::int32_t entity, std::int32_t tick ) noexcept {
		for( const demos::gate_t& gate : gates ) {
			if( gate.m_kind == kind && gate.m_entity == entity && open_at( gate, tick ) )
				return &gate;
		}

		return nullptr;
	}

	const demos::gate_t* paired( const std::vector< demos::gate_t >& gates, const demos::gate_t& one,
	                             std::int32_t tick ) noexcept {
		for( const demos::gate_t& gate : gates ) {
			if( gate.m_kind != demos::gate_kind_t::portal || gate.m_owner != one.m_owner )
				continue;

			if( gate.m_portal != one.m_portal && open_at( gate, tick ) )
				return &gate;
		}

		return nullptr;
	}

	const demos::gate_t* closing( const demos::gate_t* entry, const demos::gate_t* exit, std::int32_t tick ) noexcept {
		const demos::gate_t* first = nullptr;

		for( const demos::gate_t* gate : { entry, exit } ) {
			if( gate->m_close >= tick && ( !first || gate->m_close < first->m_close ) )
				first = gate;
		}

		return first;
	}

	bool waited_gate( demos::gate_kind_t kind ) noexcept {
		switch( kind ) {
		case demos::gate_kind_t::door:
		case demos::gate_kind_t::fizzler:
		case demos::gate_kind_t::mover:
		case demos::gate_kind_t::projector:
			return true;

		default:
			return false;
		}
	}

	// -- the place a gate is met in --

	volume_t volume_of( const demos::gate_t& gate, const demos::map_io_t* io ) noexcept {
		const demos::map_io_entity_t* entity = io ? named( *io, gate.m_name ) : nullptr;
		volume_t                      volume{ };

		if( entity && entity->m_box )
			volume = volume_of_box( entity->m_mins, entity->m_maxs );

		volume.m_center = gate.m_position;

		return volume;
	}

	volume_t volume_of_box( const vector_t& mins, const vector_t& maxs ) noexcept {
		volume_t volume{ };
		volume.m_box  = true;
		volume.m_mins = mins;
		volume.m_maxs = maxs;

		return volume;
	}

	bool meets( const volume_t& volume, const vector_t& feet ) noexcept {
		const vector_t low{ feet.m_x - hull_half, feet.m_y - hull_half, feet.m_z };
		const vector_t high{ feet.m_x + hull_half, feet.m_y + hull_half, feet.m_z + player_height };

		// do the two boxes overlap?
		if( volume.m_box ) {
			const bool on_x = low.m_x <= volume.m_maxs.m_x && high.m_x >= volume.m_mins.m_x;
			const bool on_y = low.m_y <= volume.m_maxs.m_y && high.m_y >= volume.m_mins.m_y;
			const bool on_z = low.m_z <= volume.m_maxs.m_z && high.m_z >= volume.m_mins.m_z;

			return on_x && on_y && on_z;
		}

		// or is the hull's nearest place in the ball?
		const vector_t nearest{ std::clamp( volume.m_center.m_x, low.m_x, high.m_x ),
		                        std::clamp( volume.m_center.m_y, low.m_y, high.m_y ),
		                        std::clamp( volume.m_center.m_z, low.m_z, high.m_z ) };

		return apart( nearest, volume.m_center ) <= gate_reach;
	}

	// -- the partner's presses and shots --

	std::uint32_t shot_button( std::int32_t portal ) noexcept {
		return portal == 2 ? sdk::IN_ATTACK2 : sdk::IN_ATTACK;
	}

	std::int32_t press_act( const replay_demo_t& demo, std::uint32_t button, std::int32_t tick ) noexcept {
		std::int32_t press = none;
		bool         down  = false;

		for( const demos::demo_usercmd_t& command : demo.m_commands ) {
			if( command.m_tick > tick )
				break;

			const bool now = ( command.m_command.m_buttons & button ) != 0;

			if( now && !down && command.m_tick >= tick - outcome_early - shot_span )
				press = command.m_tick;

			down = now;
		}

		return press >= 0 ? press : tick - outcome_early;
	}

	std::int32_t shot_act( const replay_demo_t& demo, const demos::gate_t& portal, std::int32_t tick ) noexcept {
		return press_act( demo, shot_button( portal.m_portal ), tick );
	}

	std::int32_t came_up( const std::vector< demos::press_change_t >& presses, std::int32_t button,
	                      std::int32_t after ) noexcept {
		for( const demos::press_change_t& change : presses ) {
			if( !change.m_down && change.m_entity == button && change.m_tick > after )
				return change.m_tick;
		}

		return none;
	}

	std::int32_t held_until( const replay_demo_t& demo, const partner_outcome_t& press ) noexcept {
		const std::int32_t up = came_up( demo.m_presses, press.m_entity, press.m_tick );

		if( up < 0 )
			return none;

		// it left the button then, or took what lay on it.
		for( const partner_outcome_t& off : demo.m_outcomes ) {
			const bool lets_go = off.m_kind == outcome_kind_t::release || off.m_kind == outcome_kind_t::pickup;

			if( lets_go && std::abs( off.m_tick - up ) <= outcome_late )
				return off.m_tick;
		}

		return none;
	}

	// -- the map's entities --

	const demos::map_io_entity_t* named( const demos::map_io_t& io, const char* name ) noexcept {
		for( const demos::map_io_entity_t& entity : io.m_entities ) {
			if( equal_without_case( entity.m_target_name, name ) )
				return &entity;
		}

		return nullptr;
	}

	bool targets( const std::string& target, const std::string& name ) noexcept {
		if( target.empty( ) || name.empty( ) )
			return false;

		if( target.back( ) == '*' )
			return starts_without_case( name.c_str( ), target.c_str( ), target.size( ) - 1 );

		return equal_without_case( target, name.c_str( ) );
	}

	bool part_of_gate( const demos::gate_t& gate, const demos::map_io_entity_t& entity ) noexcept {
		if( equal_without_case( entity.m_target_name, gate.m_name ) )
			return true;

		// a door's part: its name, a '-', and more.
		const std::size_t length = std::strlen( gate.m_name );

		if( gate.m_kind != demos::gate_kind_t::door || entity.m_target_name.size( ) <= length )
			return false;

		return starts_without_case( entity.m_target_name.c_str( ), gate.m_name, length ) &&
		       entity.m_target_name[ length ] == '-';
	}

	bool gate_source( const demos::map_io_entity_t& entity ) noexcept {
		if( demos::button_class( entity.m_class_name ) )
			return true;

		return entity.m_box && starts_without_case( entity.m_class_name.c_str( ), "trigger_", 8 );
	}

	namespace {
		// one of an entity's outputs goes to a name.
		bool sends_to( const demos::map_io_t& io, const demos::map_io_entity_t& sender,
		               const std::string& name ) noexcept {
			for( std::size_t at = 0; at < sender.m_output_count; ++at ) {
				if( targets( io.m_outputs[ sender.m_first_output + at ].m_target, name ) )
					return true;
			}

			return false;
		}

		// the entities not seen yet that send to a name: all of them seen now, and next the ones to go on from.
		void add_senders( const demos::map_io_t& io, const std::string& name, std::vector< std::size_t >& seen,
		                  std::vector< std::size_t >& next ) {
			for( std::size_t owner = 0; owner < io.m_entities.size( ); ++owner ) {
				const demos::map_io_entity_t& sender = io.m_entities[ owner ];
				const bool                    known  = std::find( seen.begin( ), seen.end( ), owner ) != seen.end( );

				if( known || !sends_to( io, sender, name ) )
					continue;

				seen.push_back( owner );

				// a source ends the way.
				if( !gate_source( sender ) )
					next.push_back( owner );
			}
		}
	}

	std::vector< std::size_t > behind( const demos::map_io_t& io, const demos::gate_t& gate ) {
		std::vector< std::size_t > seen;
		std::vector< std::size_t > now;
		std::vector< std::size_t > next;

		// from the gate's own entities,
		for( std::size_t index = 0; index < io.m_entities.size( ); ++index ) {
			if( part_of_gate( gate, io.m_entities[ index ] ) )
				now.push_back( index );
		}

		// a step back at a time: who sends to what was reached last?
		for( int depth = 0; depth <= max_depth && !now.empty( ); ++depth ) {
			next.clear( );

			for( const std::size_t reached : now )
				add_senders( io, io.m_entities[ reached ].m_target_name, seen, next );

			now.swap( next );
		}

		return seen;
	}

	bool leads_to( const demos::map_io_t& io, const std::vector< std::size_t >& sources, const char* name,
	               const vector_t& position ) noexcept {
		for( const std::size_t index : sources ) {
			const demos::map_io_entity_t& source = io.m_entities[ index ];

			if( demos::button_class( source.m_class_name ) && same_button( source, name, position ) )
				return true;
		}

		return false;
	}

	namespace {
		// a button closes the gate as it comes up again.
		bool closes_again( const demos::map_io_t& io, const demos::map_io_entity_t& button,
		                   const demos::gate_t& gate ) noexcept {
			for( std::size_t at = 0; at < button.m_output_count; ++at ) {
				const demos::map_io_output_t& output = io.m_outputs[ button.m_first_output + at ];

				if( !equal_without_case( output.m_output, "OnButtonReset" ) || !equal_without_case( output.m_input, "Close" ) )
					continue;

				const auto closed = [ & ]( const demos::map_io_entity_t& entity ) {
					return part_of_gate( gate, entity ) && targets( output.m_target, entity.m_target_name );
				};

				if( std::any_of( io.m_entities.begin( ), io.m_entities.end( ), closed ) )
					return true;
			}

			return false;
		}
	}

	std::int32_t opens_for( const demos::map_io_t& io, const std::vector< std::size_t >& sources,
	                        const demos::gate_t& gate, const char* name, const vector_t& position ) {
		for( const std::size_t index : sources ) {
			const demos::map_io_entity_t& button = io.m_entities[ index ];

			if( !demos::button_class( button.m_class_name ) || !same_button( button, name, position ) )
				continue;

			// how long does it stay down?
			const std::string* delay = demos::map_value( button, "Delay" );
			double             seconds{ };

			if( delay && parse_decimal( trim( *delay ), seconds ) && closes_again( io, button, gate ) )
				return static_cast< std::int32_t >( std::lround( seconds * ticks_per_second ) );
		}

		return none;
	}

	bool same_button( const demos::map_io_entity_t& button, const char* name, const vector_t& position ) noexcept {
		if( button.m_target_name.empty( ) || !name[ 0 ] )
			return apart( button.m_origin, position ) <= button_reach;

		return equal_without_case( button.m_target_name, name );
	}
}

#include "map_presses.h"

#include "text.h"

#include <algorithm>
#include <unordered_map>
#include <utility>

// a map's press groups, found by following each logic's inputs back to the buttons that send them.
namespace p2sr::demos {
	namespace {
		// relays are followed at most this deep back from the logic.
		constexpr int max_depth{ 8 };

		// -- a map's entities --

		bool is_class( const map_io_entity_t& entity, const char* name ) noexcept {
			return equal_without_case( entity.m_class_name, name );
		}

		// a trigger with a box.
		bool is_trigger( const map_io_entity_t& entity ) noexcept {
			return entity.m_box && starts_without_case( entity.m_class_name.c_str( ), "trigger_" );
		}

		// something a robot presses: a button, a floor button, a lever (a
		// rotating door in the lever instance).
		bool is_press( const map_io_entity_t& entity ) noexcept {
			for( const char* name :
			     { "prop_button", "prop_under_button", "prop_floor_button", "prop_under_floor_button",
			       "prop_floor_ball_button", "prop_floor_cube_button", "func_button", "func_door_rotating" } ) {
				if( is_class( entity, name ) )
					return true;
			}

			return false;
		}

		// does the entity have an output of that name?
		bool fires( const map_io_t& io, const map_io_entity_t& entity, const char* output ) noexcept {
			const std::size_t end = entity.m_first_output + entity.m_output_count;

			for( std::size_t index = entity.m_first_output; index < end; ++index ) {
				if( equal_without_case( io.m_outputs[ index ].m_output, output ) )
					return true;
			}

			return false;
		}

		// a key's number; 0 without one.
		float key_number( const map_io_entity_t& entity, const char* key ) {
			const std::string* value = map_value( entity, key );
			double             number{ };

			return value && parse_decimal( trim( *value ), number ) ? static_cast< float >( number ) : 0.0f;
		}

		// a brush entity's middle, else its origin.
		vector_t position_of( const map_io_entity_t& entity ) noexcept {
			if( !entity.m_box )
				return entity.m_origin;

			return { ( entity.m_mins.m_x + entity.m_maxs.m_x ) * 0.5f, ( entity.m_mins.m_y + entity.m_maxs.m_y ) * 0.5f,
			         ( entity.m_mins.m_z + entity.m_maxs.m_z ) * 0.5f };
		}

		// -- which outputs send an input --

		std::string key_of( const std::string& target, const std::string& input ) {
			return lowercase( target ) + '\n' + lowercase( input );
		}

		// a map's outputs by the input they send.
		struct map_inputs_t {
			explicit map_inputs_t( const map_io_t& io ) : m_io{ io }, m_owner( io.m_outputs.size( ) ) {
				for( std::size_t index = 0; index < io.m_entities.size( ); ++index )
					add_entity( index );
			}

			void add_entity( std::size_t index ) {
				const map_io_entity_t& entity = m_io.m_entities[ index ];
				const std::size_t      end    = entity.m_first_output + entity.m_output_count;

				for( std::size_t at = entity.m_first_output; at < end; ++at ) {
					const map_io_output_t& output = m_io.m_outputs[ at ];

					m_owner[ at ] = index;
					m_incoming[ key_of( output.m_target, output.m_input ) ].push_back( at );
				}
			}

			const map_io_t& m_io;

			// "<target>\n<input>", both lowercase: the outputs that send it.
			std::unordered_map< std::string, std::vector< std::size_t > > m_incoming;

			// each output's entity.
			std::vector< std::size_t > m_owner;
		};

		// -- where an input comes from --

		// a source of an input: the first entity back along the relays that isn't
		// a relay (a trigger, a button), with what it fires and the delay along
		// the way.
		struct input_source_t {
			std::size_t m_entity{ };
			std::string m_output;
			float       m_delay{ };

			// what the entity at the end is sent (a branch's SetValue 1 or 0); a relay in between doesn't change it.
			std::string m_parameter;
		};

		// the way from the logic back to the entity being looked at.
		struct path_t {
			std::string m_parameter;
			float       m_delay{ };
			int         m_depth{ };
		};

		// the inputs that make a relay-like entity fire output.
		std::vector< const char* > inputs_firing( const map_io_entity_t& entity, const std::string& output ) {
			if( is_class( entity, "logic_relay" ) && equal_without_case( output, "OnTrigger" ) )
				return { "Trigger" };

			if( is_class( entity, "func_instance_io_proxy" ) && starts_without_case( output.c_str( ), "OnProxyRelay" ) )
				return { output.c_str( ) };

			// the rest is a manager's: a state set or cleared by either robot.
			if( !is_class( entity, "logic_coop_manager" ) )
				return { };

			if( equal_without_case( output, "OnChangeToAnyTrue" ) )
				return { "SetStateATrue", "SetStateBTrue" };

			if( equal_without_case( output, "OnChangeToAllFalse" ) ||
			    equal_without_case( output, "OnChangeToAnyFalse" ) )
				return { "SetStateAFalse", "SetStateBFalse" };

			return { };
		}

		// follows an input back to its sources, each output once.
		struct tracer_t {
			void trace( const std::string& name, const std::string& input, const path_t& path ) {
				const auto found = m_inputs.m_incoming.find( key_of( name, input ) );

				if( found == m_inputs.m_incoming.end( ) )
					return;

				for( const std::size_t output : found->second ) {
					if( std::find( m_seen.begin( ), m_seen.end( ), output ) != m_seen.end( ) )
						continue;

					m_seen.push_back( output );
					follow( output, path );
				}
			}

			// one output that sends the input: a source, or a relay to go on from.
			void follow( std::size_t output_index, const path_t& path ) {
				const map_io_output_t& output = m_inputs.m_io.m_outputs[ output_index ];
				const std::size_t      from   = m_inputs.m_owner[ output_index ];
				const map_io_entity_t& entity = m_inputs.m_io.m_entities[ from ];

				// the last output before the logic says what it is sent.
				path_t back{ };
				back.m_parameter = path.m_depth == 0 ? output.m_parameter : path.m_parameter;
				back.m_delay     = path.m_delay + output.m_delay;
				back.m_depth     = path.m_depth + 1;

				const std::vector< const char* > firing = inputs_firing( entity, output.m_output );
				const bool relay = !is_trigger( entity ) && !is_press( entity ) && !firing.empty( );

				// can it be followed further back?
				if( relay && !entity.m_target_name.empty( ) && path.m_depth < max_depth ) {
					for( const char* relayed : firing )
						trace( entity.m_target_name, relayed, back );

					return;
				}

				input_source_t source{ };
				source.m_entity    = from;
				source.m_output    = output.m_output;
				source.m_delay     = back.m_delay;
				source.m_parameter = back.m_parameter;
				m_sources.push_back( std::move( source ) );
			}

			const map_inputs_t&           m_inputs;
			std::vector< std::size_t >    m_seen{ };
			std::vector< input_source_t > m_sources{ };
		};

		// the sources of input to the entities named name.
		std::vector< input_source_t > input_sources( const map_inputs_t& inputs, const std::string& name,
		                                             const char* input ) {
			tracer_t tracer{ inputs };
			tracer.trace( name, input, path_t{ } );

			return std::move( tracer.m_sources );
		}

		// -- how long a press counts --

		// a lever swings open at speed degrees a second, stays wait seconds, then closes.
		float lever_time( const map_io_entity_t& entity ) {
			const float speed = key_number( entity, "speed" );

			return ( speed > 0.0f ? key_number( entity, "distance" ) / speed : 0.0f ) + key_number( entity, "wait" );
		}

		// the time from a press to the output that releases it; false when that output doesn't.
		bool release_time( const map_io_entity_t& entity, const input_source_t& press, const input_source_t& release,
		                   float& held ) {
			held = 0.0f;

			// the press takes itself back, when that comes later.
			if( release.m_output == press.m_output )
				return !( release.m_delay <= press.m_delay );

			if( equal_without_case( release.m_output, "OnButtonReset" ) ) {
				held = key_number( entity, "Delay" );
				return true;
			}

			if( !is_class( entity, "func_door_rotating" ) )
				return false;

			held = lever_time( entity );

			return true;
		}

		// how long a press counts: from its source in pressed until the source
		// in released from the same entity; -1 when nothing releases it.
		float press_length( const map_io_t& io, const input_source_t& press,
		                    const std::vector< input_source_t >& released ) {
			const map_io_entity_t& entity = io.m_entities[ press.m_entity ];
			float                  length = -1.0f;

			for( const input_source_t& release : released ) {
				if( release.m_entity != press.m_entity )
					continue;

				// held: the press lasts as long as the robot stands on it.
				if( release.m_output != press.m_output && equal_without_case( release.m_output, "OnUnPressed" ) )
					return 0.0f;

				float held{ };

				if( !release_time( entity, press, release, held ) )
					continue;

				// the first release ends it.
				const float span = held + release.m_delay - press.m_delay;
				length           = length < 0.0f ? span : std::min( length, span );
			}

			return length;
		}

		// -- the presses of each logic --

		bool same_press( const map_press_t& one, const map_press_t& other ) noexcept {
			if( one.m_entity != other.m_entity )
				return false;

			return one.m_position.m_x == other.m_position.m_x && one.m_position.m_y == other.m_position.m_y &&
			       one.m_position.m_z == other.m_position.m_z;
		}

		// the presses among set, the sources of an input to hears that one of
		// cleared undoes, added to presses; false when a source isn't one.
		bool add_presses( const map_io_t& io, const std::string& hears, const std::vector< input_source_t >& set,
		                  const std::vector< input_source_t >& cleared, std::vector< map_press_t >& presses ) {
			for( const input_source_t& source : set ) {
				const map_io_entity_t& entity = io.m_entities[ source.m_entity ];
				const float            lasts  = is_press( entity ) ? press_length( io, source, cleared ) : -1.0f;

				if( lasts < 0.0f )
					return false;

				map_press_t press{ };
				press.m_entity   = entity.m_target_name.empty( ) ? entity.m_class_name : entity.m_target_name;
				press.m_position = position_of( entity );
				press.m_hears    = hears;
				press.m_lasts    = lasts;

				// each only once.
				const bool known = std::any_of( presses.begin( ), presses.end( ), [ &press ]( const map_press_t& one ) {
					return same_press( one, press );
				} );

				if( !known )
					presses.push_back( std::move( press ) );
			}

			return !set.empty( );
		}

		// the presses that send one input, taken back by another.
		bool add_input( const map_inputs_t& inputs, const std::string& name, const char* set, const char* cleared,
		                std::vector< map_press_t >& presses ) {
			return add_presses( inputs.m_io, name, input_sources( inputs, name, set ),
			                    input_sources( inputs, name, cleared ), presses );
		}

		// both robots' states have to be set by presses.
		bool manager_presses( const map_inputs_t& inputs, const std::string& name,
		                      std::vector< map_press_t >& presses ) {
			return add_input( inputs, name, "SetStateATrue", "SetStateAFalse", presses ) &&
			       add_input( inputs, name, "SetStateBTrue", "SetStateBFalse", presses );
		}

		// a branch's presses: those that send it 1, taken back by those that send anything else.
		bool branch_presses( const map_inputs_t& inputs, const std::string& branch,
		                     std::vector< map_press_t >& presses ) {
			std::vector< input_source_t > set = input_sources( inputs, branch, "SetValue" );

			const auto clears =
			    std::stable_partition( set.begin( ), set.end( ),
			                           []( const input_source_t& source ) { return source.m_parameter == "1"; } );

			const std::vector< input_source_t > cleared( clears, set.end( ) );
			set.erase( clears, set.end( ) );

			return add_presses( inputs.m_io, branch, set, cleared, presses );
		}

		// any other listener (a dropper's, a laser's) has a branch no press sets.
		bool listener_presses( const map_inputs_t& inputs, const map_io_entity_t& listener,
		                       std::vector< map_press_t >& presses ) {
			for( const auto& [ key, branch ] : listener.m_values ) {
				if( !starts_without_case( key.c_str( ), "Branch" ) )
					continue;

				if( !branch_presses( inputs, branch, presses ) )
					return false;
			}

			return true;
		}

		// the presses a logic waits for; false when it isn't one that waits for presses only.
		bool logic_presses( const map_inputs_t& inputs, const map_io_entity_t& logic,
		                    std::vector< map_press_t >& presses ) {
			const map_io_t&    io   = inputs.m_io;
			const std::string& name = logic.m_target_name;

			if( is_class( logic, "logic_branch_listener" ) )
				return fires( io, logic, "OnAllTrue" ) && listener_presses( inputs, logic, presses );

			// the others hear by their name.
			if( name.empty( ) )
				return false;

			if( is_class( logic, "logic_coop_manager" ) )
				return fires( io, logic, "OnChangeToAllTrue" ) && manager_presses( inputs, name, presses );

			if( !is_class( logic, "math_counter" ) || !( key_number( logic, "max" ) >= 2.0f ) )
				return false;

			return fires( io, logic, "OnHitMax" ) && add_input( inputs, name, "Add", "Subtract", presses );
		}
	}

	std::vector< press_group_t > press_groups( const map_io_t& io ) {
		const map_inputs_t           inputs{ io };
		std::vector< press_group_t > groups;

		for( std::size_t index = 0; index < io.m_entities.size( ); ++index ) {
			press_group_t group;
			group.m_entity = index;

			// one press alone needs no other robot.
			if( !logic_presses( inputs, io.m_entities[ index ], group.m_presses ) || group.m_presses.size( ) < 2 )
				continue;

			groups.push_back( std::move( group ) );
		}

		return groups;
	}
}

#include "map_presses.h"

#include "text.h"

#include <algorithm>
#include <unordered_map>
#include <utility>

namespace p2sr::demos {
	namespace {
		// relays are followed at most this deep back from the logic.
		constexpr int max_depth{ 8 };

		std::string key_of( const std::string& target, const std::string& input ) {
			return lowercase( target ) + '\n' + lowercase( input );
		}

		// a map's outputs by the input they send.
		struct map_inputs_t {
			const map_io_t& m_io;
			// "<target>\n<input>", both lowercase: the outputs that send it.
			std::unordered_map< std::string, std::vector< std::size_t > > m_incoming;
			std::vector< std::size_t >                                    m_owner;  // each output's entity

			explicit map_inputs_t( const map_io_t& io ) : m_io{ io }, m_owner( io.m_outputs.size( ) ) {
				for( std::size_t index = 0; index < io.m_entities.size( ); ++index ) {
					const map_io_entity_t& entity = io.m_entities[ index ];

					for( std::size_t output = entity.m_first_output;
					     output < entity.m_first_output + entity.m_output_count; ++output ) {
						m_owner[ output ] = index;
						m_incoming[ key_of( io.m_outputs[ output ].m_target, io.m_outputs[ output ].m_input ) ]
						    .push_back( output );
					}
				}
			}
		};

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

		bool is_class( const map_io_entity_t& entity, const char* name ) noexcept {
			return equal_without_case( entity.m_class_name, name );
		}

		// a trigger with a box.
		bool is_trigger( const map_io_entity_t& entity ) noexcept {
			return entity.m_box && starts_without_case( entity.m_class_name.c_str( ), "trigger_" );
		}

		// the entity's first output of that name; null when it fires none.
		const map_io_output_t* first_output( const map_io_t& io, const map_io_entity_t& entity,
		                                     const char* output ) noexcept {
			for( std::size_t index = entity.m_first_output; index < entity.m_first_output + entity.m_output_count;
			     ++index ) {
				if( equal_without_case( io.m_outputs[ index ].m_output, output ) )
					return &io.m_outputs[ index ];
			}

			return nullptr;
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

		// the inputs that make a relay-like entity fire output.
		std::vector< const char* > inputs_firing( const map_io_entity_t& entity, const std::string& output ) {
			if( is_class( entity, "logic_relay" ) && equal_without_case( output, "OnTrigger" ) )
				return { "Trigger" };

			if( is_class( entity, "func_instance_io_proxy" ) && starts_without_case( output.c_str( ), "OnProxyRelay" ) )
				return { output.c_str( ) };

			if( is_class( entity, "logic_coop_manager" ) && equal_without_case( output, "OnChangeToAnyTrue" ) )
				return { "SetStateATrue", "SetStateBTrue" };

			if( is_class( entity, "logic_coop_manager" ) && ( equal_without_case( output, "OnChangeToAllFalse" ) ||
			                                                  equal_without_case( output, "OnChangeToAnyFalse" ) ) )
				return { "SetStateAFalse", "SetStateBFalse" };

			return { };
		}

		void trace( const map_inputs_t& inputs, const std::string& name, const std::string& input,
		            const std::string& parameter, float delay, int depth, std::vector< std::size_t >& seen,
		            std::vector< input_source_t >& out ) {
			const auto found = inputs.m_incoming.find( key_of( name, input ) );

			if( found == inputs.m_incoming.end( ) )
				return;

			for( const std::size_t output_index : found->second ) {
				if( std::find( seen.begin( ), seen.end( ), output_index ) != seen.end( ) )
					continue;

				seen.push_back( output_index );

				const map_io_output_t& output = inputs.m_io.m_outputs[ output_index ];
				const std::size_t      from   = inputs.m_owner[ output_index ];
				const map_io_entity_t& entity = inputs.m_io.m_entities[ from ];
				const float            at     = delay + output.m_delay;
				const auto             firing = inputs_firing( entity, output.m_output );
				const std::string&     sent   = depth == 0 ? output.m_parameter : parameter;

				if( is_trigger( entity ) || is_press( entity ) || firing.empty( ) || entity.m_target_name.empty( ) ||
				    depth >= max_depth ) {
					out.push_back( { from, output.m_output, at, sent } );
					continue;
				}

				for( const char* relayed : firing )
					trace( inputs, entity.m_target_name, relayed, sent, at, depth + 1, seen, out );
			}
		}

		// the sources of input to the entities named name.
		std::vector< input_source_t > input_sources( const map_inputs_t& inputs, const std::string& name,
		                                             const char* input ) {
			std::vector< std::size_t >    seen;
			std::vector< input_source_t > out;

			trace( inputs, name, input, std::string{ }, 0.0f, 0, seen, out );

			return out;
		}

		float key_number( const map_io_entity_t& entity, const char* key ) {
			const std::string* value = map_value( entity, key );
			double             number{ };

			return value && parse_decimal( trim( *value ), number ) ? static_cast< float >( number ) : 0.0f;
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

				float held{ };

				if( release.m_output == press.m_output ) {
					if( release.m_delay <= press.m_delay )
						continue;  // else the press takes itself back
				} else if( equal_without_case( release.m_output, "OnUnPressed" ) ) {
					return 0.0f;  // held: the press lasts as long as the robot stands on it
				} else if( equal_without_case( release.m_output, "OnButtonReset" ) ) {
					held = key_number( entity, "Delay" );
				} else if( is_class( entity, "func_door_rotating" ) ) {
					// a lever swings open at speed degrees a second, stays wait seconds, then closes.
					const float speed = key_number( entity, "speed" );
					held              = ( speed > 0.0f ? key_number( entity, "distance" ) / speed : 0.0f ) +
					       key_number( entity, "wait" );
				} else {
					continue;
				}

				const float span = held + release.m_delay - press.m_delay;
				length           = length < 0.0f ? span : std::min( length, span );
			}

			return length;
		}

		vector_t position_of( const map_io_entity_t& entity ) noexcept {
			if( !entity.m_box )
				return entity.m_origin;

			return { ( entity.m_mins.m_x + entity.m_maxs.m_x ) * 0.5f, ( entity.m_mins.m_y + entity.m_maxs.m_y ) * 0.5f,
			         ( entity.m_mins.m_z + entity.m_maxs.m_z ) * 0.5f };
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

				const map_press_t press{ entity.m_target_name.empty( ) ? entity.m_class_name : entity.m_target_name,
				                         position_of( entity ), hears, lasts };

				if( std::none_of( presses.begin( ), presses.end( ), [ & ]( const map_press_t& known ) {
					    return known.m_entity == press.m_entity && known.m_position.m_x == press.m_position.m_x &&
					           known.m_position.m_y == press.m_position.m_y &&
					           known.m_position.m_z == press.m_position.m_z;
				    } ) )
					presses.push_back( press );
			}

			return !set.empty( );
		}

		bool manager_presses( const map_inputs_t& inputs, const std::string& name,
		                      std::vector< map_press_t >& presses ) {
			return add_presses( inputs.m_io, name, input_sources( inputs, name, "SetStateATrue" ),
			                    input_sources( inputs, name, "SetStateAFalse" ), presses ) &&
			       add_presses( inputs.m_io, name, input_sources( inputs, name, "SetStateBTrue" ),
			                    input_sources( inputs, name, "SetStateBFalse" ), presses );
		}

		// any other listener (a dropper's, a laser's) has a branch no press sets.
		bool listener_presses( const map_inputs_t& inputs, const map_io_entity_t& listener,
		                       std::vector< map_press_t >& presses ) {
			for( const auto& [ key, branch ] : listener.m_values ) {
				if( !starts_without_case( key.c_str( ), "Branch" ) )
					continue;

				std::vector< input_source_t > set = input_sources( inputs, branch, "SetValue" );
				const auto                    clears =
				    std::stable_partition( set.begin( ), set.end( ),
				                           []( const input_source_t& source ) { return source.m_parameter == "1"; } );
				const std::vector< input_source_t > cleared( clears, set.end( ) );

				set.erase( clears, set.end( ) );

				if( !add_presses( inputs.m_io, branch, set, cleared, presses ) )
					return false;
			}

			return true;
		}
	}

	std::vector< press_group_t > press_groups( const map_io_t& io ) {
		const map_inputs_t           inputs{ io };
		std::vector< press_group_t > groups;

		for( std::size_t index = 0; index < io.m_entities.size( ); ++index ) {
			const map_io_entity_t& logic = io.m_entities[ index ];
			const std::string&     name  = logic.m_target_name;
			press_group_t          group;

			group.m_entity = index;

			bool found{ };

			if( is_class( logic, "logic_branch_listener" ) )
				found = first_output( io, logic, "OnAllTrue" ) && listener_presses( inputs, logic, group.m_presses );
			else if( is_class( logic, "logic_coop_manager" ) && !name.empty( ) )
				found = first_output( io, logic, "OnChangeToAllTrue" ) &&
				        manager_presses( inputs, name, group.m_presses );
			else if( is_class( logic, "math_counter" ) && !name.empty( ) && key_number( logic, "max" ) >= 2.0f )
				found = first_output( io, logic, "OnHitMax" ) &&
				        add_presses( io, name, input_sources( inputs, name, "Add" ),
				                     input_sources( inputs, name, "Subtract" ), group.m_presses );

			if( found && group.m_presses.size( ) >= 2 )
				groups.push_back( std::move( group ) );
		}

		return groups;
	}
}

#include "player_model.h"

#include "address.h"
#include "coop_logic.h"
#include "engine_signatures.h"
#include "interfaces/engine.h"
#include "vmt.h"

#include <limits>

namespace p2sr {

	namespace {
		// a temporary model the game never takes away by itself: until its
		// time of death is 0 (docs/re/ghost.md). the time given here also
		// marks it as ours.
		constexpr int   keep_until_dead{ 0x400000 };
		constexpr float our_time{ 1048577.0f };

		// the game's list of temporary models: the nodes, and the first one.
		constexpr std::ptrdiff_t temp_list_nodes{ 52 };
		constexpr std::ptrdiff_t temp_list_head{ 64 };
		constexpr std::uint16_t  temp_list_end{ 0xffff };

		struct temp_node_t {
			void*         m_entity;
			std::uint16_t m_previous;
			std::uint16_t m_next;
		};

		// IClientAlphaProperty::SetAlphaModulation and SetRenderFX( effect,
		// render mode, start, duration ), from the public SDK. the normal
		// render mode ignores alpha; the see-through one doesn't.
		constexpr std::size_t set_alpha_modulation_slot{ 1 };
		constexpr std::size_t set_render_fx_slot{ 2 };
		constexpr int         see_through_mode{ 2 };

		// the player models' pose parameters that the animations blend by,
		// each kept as 0 to 1 over its range of -1 to 1.
		constexpr std::size_t move_y_parameter{ 4 };
		constexpr std::size_t move_x_parameter{ 5 };

		// the animations, by name; the second is another model's name for it.
		constexpr const char* animation_names[][ 2 ]{
		    { "portalgun_standing_idle", nullptr },
		    { "portalgun_run", nullptr },
		    { "portalgun_crouch_idle", nullptr },
		    { "portalgun_crouchWalk", nullptr },
		    { "portalgun_jump_float", "portalgun_jumpfloat" },
		};
		static_assert( sizeof( animation_names ) / sizeof( animation_names[ 0 ] ) == static_cast< std::size_t >( player_animation_t::count ) );

		// a direct call's target inside the module; null for anything else.
		Address call_in( const Module& module, Address call ) {
			const Address target = call.call_target( );
			return module.contains( target ) ? target : Address{ };
		}
	}

	const char* default_player_model( robot_t robot ) noexcept {
		switch( robot ) {
		case robot_t::blue:
			return "models/player/ballbot/ballbot.mdl";
		case robot_t::orange:
			return "models/player/eggbot/eggbot.mdl";
		default:
			return "models/player/chell/player.mdl";
		}
	}

	bool PlayerModel::install( const portal2_modules_t& modules, const game::engine_signatures_t& signatures, const sdk::client_class_t* classes, sdk::IVModelInfoClient* model_info,
	                           const char*& problem ) {
		problem = nullptr;
		if( installed( ) )
			return false;
		if( !model_info || !signatures.model_info_get_model_index_slot || !signatures.temp_models || !signatures.pose_entity ) {
			problem = "ghost: the player model isn't known on this OS; the ghost is drawn as a plain figure";
			return false;
		}

		const Address temp_models = modules.m_client.find( signatures.temp_models );
		const Address pose        = modules.m_client.find( signatures.pose_entity );
		if( !temp_models || !pose ) {
			problem = "ghost: the game's temporary models weren't found; the ghost is drawn as a plain figure";
			return false;
		}
		const Address set_origin      = call_in( modules.m_client, pose.add( signatures.xref_pose_entity_set_origin ) );
		const Address set_angles      = call_in( modules.m_client, pose.add( signatures.xref_pose_entity_set_angles ) );
		const Address lookup_sequence = call_in( modules.m_client, pose.add( signatures.xref_pose_entity_lookup_sequence ) );
		const Address set_sequence    = call_in( modules.m_client, pose.add( signatures.xref_pose_entity_set_sequence ) );
		const Address set_cycle       = call_in( modules.m_client, pose.add( signatures.xref_pose_entity_set_cycle ) );
		if( !set_origin || !set_angles || !lookup_sequence || !set_sequence || !set_cycle ) {
			problem = "ghost: the game's animation calls weren't found; the ghost is drawn as a plain figure";
			return false;
		}

		const sdk::client_class_t* animating = find_client_class( classes, "CBaseAnimating" );
		const sdk::recv_table_t*   table     = animating ? animating->m_table : nullptr;
		m_model_index                        = recv_prop_offset( table, "m_nModelIndex" );
		m_render_colour                      = recv_prop_offset( table, "m_clrRender" );
		m_pose_parameters                    = recv_prop_offset( table, "m_flPoseParameter" );
		if( m_model_index <= 0 || m_render_colour <= 0 || m_pose_parameters <= 0 ) {
			problem = "ghost: the client's model fields weren't found; the ghost is drawn as a plain figure";
			return false;
		}

		m_set_origin      = set_origin.as< set_vector_fn_t >( );
		m_set_angles      = set_angles.as< set_vector_fn_t >( );
		m_lookup_sequence = lookup_sequence.as< lookup_sequence_fn_t >( );
		m_set_sequence    = set_sequence.as< set_sequence_fn_t >( );
		m_set_cycle       = set_cycle.as< set_cycle_fn_t >( );

		m_model_info           = model_info;
		m_temp_models          = temp_models.at< void** >( signatures.xref_temp_models_global );
		m_get_model_index_slot = signatures.model_info_get_model_index_slot;
		m_get_model_slot       = m_get_model_index_slot - 1;
		m_alpha_slot           = signatures.client_unknown_alpha_property_slot;
		m_die                  = signatures.temp_model_die;
		m_spawn_slot           = signatures.temp_models_spawn_slot;
		return true;
	}

	void PlayerModel::remove( ) {
		hide( );
		m_spawn_slot = 0;
	}

	bool PlayerModel::alive( ) const noexcept {
		const Address models{ m_temp_models ? *m_temp_models : nullptr };
		if( !m_entity || !models )
			return false;

		const auto* nodes = models.at< const temp_node_t* >( temp_list_nodes );
		for( std::uint16_t node = models.at< std::uint16_t >( temp_list_head ); nodes && node != temp_list_end; node = nodes[ node ].m_next ) {
			if( nodes[ node ].m_entity == m_entity )
				return Address{ m_entity }.at< float >( m_die ) == our_time;
		}
		return false;
	}

	const void* PlayerModel::model_for( const void* player, robot_t robot ) {
		const int   index = player ? Address{ player }.at< std::int16_t >( m_model_index ) : 0;
		const void* model = index > 0 ? call_virtual< const void* >( m_model_info, m_get_model_slot, index ) : nullptr;
		m_default         = !model;
		if( m_default ) {
			const int known = call_virtual< int >( m_model_info, m_get_model_index_slot, default_player_model( robot ) );
			model           = known > 0 ? call_virtual< const void* >( m_model_info, m_get_model_slot, known ) : nullptr;
		}
		return model;
	}

	bool PlayerModel::show( const player_pose_t& pose, const void* player, robot_t robot ) {
		if( !installed( ) || !*m_temp_models )
			return false;

		const void* model = model_for( player, robot );
		const bool  there = alive( );
		if( !model || ( there && model != m_model ) )
			hide( );
		if( !model )
			return false;

		const vector_t angles{ 0.0f, pose.m_yaw, 0.0f };
		if( !there || model != m_model ) {
			const vector_t still{ };
			m_entity = call_virtual< void* >( *m_temp_models, m_spawn_slot, model, &pose.m_position, &angles, &still, 1.0f, keep_until_dead );
			m_model  = model;
			if( !m_entity )
				return false;
			*Address{ m_entity }.add( m_die ).as< float* >( ) = our_time;
			if( void* alpha = call_virtual< void* >( m_entity, m_alpha_slot ) )
				call_virtual< void, int, int, float, float >( alpha, set_render_fx_slot, 0, see_through_mode, std::numeric_limits< float >::max( ), 0.0f );
			for( std::size_t animation = 0; animation < static_cast< std::size_t >( player_animation_t::count ); ++animation ) {
				const auto& names = animation_names[ animation ];
				int&        found = m_sequences[ animation ];
				found             = m_lookup_sequence( m_entity, names[ 0 ] );
				if( found < 0 && names[ 1 ] )
					found = m_lookup_sequence( m_entity, names[ 1 ] );
				// a model without it stands.
				if( found < 0 )
					found = animation > 0 ? m_sequences[ 0 ] : 0;
			}
		}

		m_set_origin( m_entity, pose.m_position );
		m_set_angles( m_entity, angles );
		m_set_sequence( m_entity, m_sequences[ static_cast< std::size_t >( pose.m_animation ) ] );
		m_set_cycle( m_entity, pose.m_cycle );

		auto* parameters               = Address{ m_entity }.add( m_pose_parameters ).as< float* >( );
		parameters[ move_x_parameter ] = pose.m_move_x * 0.5f + 0.5f;
		parameters[ move_y_parameter ] = pose.m_move_y * 0.5f + 0.5f;

		// the tint's alpha goes through the alpha property, so the game draws
		// the model with the see-through ones.
		auto* colour = Address{ m_entity }.add( m_render_colour ).as< std::uint8_t* >( );
		for( int channel = 0; channel < 3; ++channel )
			colour[ channel ] = static_cast< std::uint8_t >( pose.m_colour >> ( 16 - channel * 8 ) );
		if( void* alpha = call_virtual< void* >( m_entity, m_alpha_slot ) )
			call_virtual< void, std::uint8_t >( alpha, set_alpha_modulation_slot, static_cast< std::uint8_t >( pose.m_colour >> 24 ) );
		return true;
	}

	// the game takes it away on its next unpaused frame; until then it is
	// invisible.
	void PlayerModel::hide( ) {
		if( installed( ) && alive( ) ) {
			*Address{ m_entity }.add( m_die ).as< float* >( ) = 0.0f;
			if( void* alpha = call_virtual< void* >( m_entity, m_alpha_slot ) )
				call_virtual< void, std::uint8_t >( alpha, set_alpha_modulation_slot, std::uint8_t{ 0 } );
		}
		m_entity = nullptr;
		m_model  = nullptr;
	}

}

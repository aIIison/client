#include "player_model.h"

#include "address.h"
#include "coop_logic.h"
#include "engine_signatures.h"
#include "interfaces/engine.h"
#include "interfaces/temp_models.h"

#include <limits>

namespace p2sr {

	namespace {
		// a temporary model the game never takes away by itself: until its
		// time of death is 0 (docs/re/ghost.md). the time given here also
		// marks it as ours.
		constexpr int   keep_until_dead{ 0x400000 };
		constexpr float our_time{ 1048577.0f };

		// the normal render mode ignores alpha; the see-through one doesn't.
		constexpr int see_through_mode{ 2 };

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
		const sdk::recv_table_t*   table     = animating ? animating->m_pRecvTable : nullptr;
		m_model_index                        = recv_prop_offset( table, "m_nModelIndex" );
		m_render_colour                      = recv_prop_offset( table, "m_clrRender" );
		m_pose_parameters                    = recv_prop_offset( table, "m_flPoseParameter" );
		if( !m_model_index.known( ) || !m_render_colour.known( ) || !m_pose_parameters.known( ) ) {
			problem = "ghost: the client's model fields weren't found; the ghost is drawn as a plain figure";
			return false;
		}

		m_set_origin      = set_origin.as< set_vector_fn_t >( );
		m_set_angles      = set_angles.as< set_vector_fn_t >( );
		m_lookup_sequence = lookup_sequence.as< lookup_sequence_fn_t >( );
		m_set_sequence    = set_sequence.as< set_sequence_fn_t >( );
		m_set_cycle       = set_cycle.as< set_cycle_fn_t >( );

		m_model_info  = model_info;
		m_temp_models = temp_models.operand< sdk::CTempEnts** >( signatures.xref_temp_models_global );
		return true;
	}

	void PlayerModel::remove( ) {
		hide( );
		m_temp_models = nullptr;
	}

	bool PlayerModel::alive( ) const noexcept {
		sdk::CTempEnts* models = m_temp_models ? *m_temp_models : nullptr;
		if( !m_entity || !models )
			return false;

		const utl_linked_list_t& list  = models->m_TempEnts( );
		const auto*              nodes = reinterpret_cast< const utl_list_node_t< sdk::C_LocalTempEntity* >* >( list.m_memory );
		for( std::uint16_t node = list.m_head; nodes && node != invalid_list_index; node = nodes[ node ].m_next ) {
			if( nodes[ node ].m_element == m_entity )
				return m_entity->die( ) == our_time;
		}
		return false;
	}

	const void* PlayerModel::model_for( const void* player, robot_t robot ) {
		const int   index = player ? m_model_index.of( player ) : 0;
		const void* model = index > 0 ? m_model_info->GetModel( index ) : nullptr;
		m_default         = !model;
		if( m_default ) {
			const int known = m_model_info->GetModelIndex( default_player_model( robot ) );
			model           = known > 0 ? m_model_info->GetModel( known ) : nullptr;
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
			m_entity = ( *m_temp_models )->SpawnTempModel( model, pose.m_position, angles, still, 1.0f, keep_until_dead );
			m_model  = model;
			if( !m_entity )
				return false;
			m_entity->die( ) = our_time;
			if( sdk::IClientAlphaProperty* alpha = m_entity->GetClientAlphaProperty( ) )
				alpha->SetRenderFX( 0, see_through_mode, std::numeric_limits< float >::max( ), 0.0f );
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

		pose_parameters_t& parameters  = m_pose_parameters.of( m_entity );
		parameters[ move_x_parameter ] = pose.m_move_x * 0.5f + 0.5f;
		parameters[ move_y_parameter ] = pose.m_move_y * 0.5f + 0.5f;

		// the tint's alpha goes through the alpha property, so the game draws
		// the model with the see-through ones.
		colour_t& colour = m_render_colour.of( m_entity );
		for( int channel = 0; channel < 3; ++channel )
			colour[ channel ] = static_cast< std::uint8_t >( pose.m_colour >> ( 16 - channel * 8 ) );
		if( sdk::IClientAlphaProperty* alpha = m_entity->GetClientAlphaProperty( ) )
			alpha->SetAlphaModulation( static_cast< std::uint8_t >( pose.m_colour >> 24 ) );
		return true;
	}

	// the game takes it away on its next unpaused frame; until then it is
	// invisible.
	void PlayerModel::hide( ) {
		if( installed( ) && alive( ) ) {
			m_entity->die( ) = 0.0f;
			if( sdk::IClientAlphaProperty* alpha = m_entity->GetClientAlphaProperty( ) )
				alpha->SetAlphaModulation( 0 );
		}
		m_entity = nullptr;
		m_model  = nullptr;
	}

}

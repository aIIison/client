#include "player_model.h"

#include "client/entities.h"
#include "client/renderable.h"
#include "engine/models.h"
#include "materialsystem/material_system.h"

#include <algorithm>
#include <iterator>
#include <limits>

namespace p2sr {

	namespace {
		// the time of death that marks a temporary model as ours. the game takes one that never dies away only when this
		// is 0 (docs/re/ghost.md).
		constexpr float our_time{ 1048577.0f };

		// what to look for in a model for each animation, from the best to the nearest: the activities the game plays a
		// player's animations by, as a mod's model has its own names (docs/re/ghost.md). Valve's have several animations
		// for standing and running, so theirs come first, by name: the ghost always moves the same.
		// clang-format off
		constexpr const char* animation_names[][ 5 ]{
		    { "portalgun_standing_idle",   "ACT_MP_STAND_PRIMARY", "ACT_MP_STAND_IDLE" },
		    { "portalgun_run",             "ACT_MP_RUN_PRIMARY",   "ACT_MP_RUN",             "ACT_MP_WALK_PRIMARY", "ACT_MP_WALK" },
		    { "ACT_MP_CROUCH_PRIMARY",     "ACT_MP_CROUCH_IDLE" },
		    { "ACT_MP_CROUCHWALK_PRIMARY", "ACT_MP_CROUCHWALK",    "ACT_MP_CROUCH_PRIMARY",  "ACT_MP_CROUCH_IDLE" },
		    { "ACT_MP_JUMP_FLOAT_PRIMARY", "ACT_MP_JUMP_FLOAT",    "ACT_MP_AIRWALK_PRIMARY", "ACT_MP_AIRWALK",      "ACT_MP_JUMP_START_PRIMARY" },
		};
		// clang-format on
		static_assert( std::size( animation_names ) == player_animation_count );

		// the game's own untextured, see-through material: UnlitGeneric in white at half alpha, tinted by the
		// model's colour and alpha (docs/re/ghost.md).
		constexpr const char* ghost_material{ "debug/debugtranslucentsinglecolor" };

		// what our copy of a renderable's table draws with. one player model is drawn at a time, on the game thread.
		struct untextured_draw_t {
			sdk::IVModelRender* m_model_render{ };
			sdk::IMaterial*     m_material{ };
		};

		untextured_draw_t untextured_draw;

		// everything the model is posed with.
		bool poses_found( ) {
			return &sdk::C_BaseEntity::SetAbsOrigin && &sdk::C_BaseEntity::SetAbsAngles &&
			       &sdk::C_BaseAnimating::LookupSequence && &sdk::C_BaseAnimating::SelectWeightedSequence &&
			       &sdk::C_BaseAnimating::SetSequence && &sdk::C_BaseAnimating::SetCycle &&
			       &sdk::C_BaseAnimating::ScriptSetPoseParameter;
		}

		// the first of the names that the model has; -1 when it has none.
		int find_sequence( sdk::C_BaseAnimating* entity, const char* const ( &names )[ 5 ] ) {
			for( const char* name : names ) {
				const int found = name ? sdk::C_BaseAnimating::LookupSequence( entity, name ) : -1;
				if( found >= 0 )
					return found;
			}

			return -1;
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

	// -- install --

	bool PlayerModel::install( const sources_t& sources, const char*& problem ) {
		problem = nullptr;

		if( installed( ) )
			return false;

		if( !sources.m_model_info || !sources.m_model_render || !sources.m_material_system ) {
			problem = "ghost: the engine's models or materials weren't found; the ghost is drawn as a plain figure";
			return false;
		}

		sdk::CTempEnts** const temp_models = &sdk::tempents;
		if( !temp_models ) {
			problem = "ghost: the game's temporary models weren't found; the ghost is drawn as a plain figure";
			return false;
		}

		if( !poses_found( ) ) {
			problem = "ghost: the game's animation calls weren't found; the ghost is drawn as a plain figure";
			return false;
		}

		if( !sdk::C_BaseAnimating::fields( ).model_known( ) ) {
			problem = "ghost: the client's model fields weren't found; the ghost is drawn as a plain figure";
			return false;
		}

		// drawn untextured, or not at all.
		sdk::IMaterial* material = sources.m_material_system->FindMaterial( ghost_material, sdk::TEXTURE_GROUP_MODEL, false,
		                                                                    nullptr );
		if( !material ) {
			problem = "ghost: the game's untextured material wasn't found; the ghost is drawn as a plain figure";
			return false;
		}

		material->IncrementReferenceCount( );
		m_material      = material;
		untextured_draw = { sources.m_model_render, material };

		// setting this last makes it installed.
		m_model_info  = sources.m_model_info;
		m_temp_models = temp_models;

		return true;
	}

	void PlayerModel::remove( ) {
		hide( );
		m_temp_models = nullptr;

		m_DrawModel.remove( );
		m_GetClientModelRenderable.remove( );
		m_game_table = nullptr;

		if( m_material )
			m_material->DecrementReferenceCount( );

		m_material      = nullptr;
		untextured_draw = { };
	}

	// -- drawing it untextured --

	int PlayerModel::DrawModel( sdk::IClientRenderable* renderable, int flags, const void* instance ) {
		const untextured_draw_t& draw = untextured_draw;

		draw.m_model_render->ForcedMaterialOverride( draw.m_material, 0 );
		const int drawn = m_DrawModel.original( renderable, flags, instance );
		draw.m_model_render->ForcedMaterialOverride( nullptr, 0 );

		return drawn;
	}

	void* PlayerModel::GetClientModelRenderable( sdk::IClientRenderable* ) {
		return nullptr;
	}

	void**& PlayerModel::renderable_table( ) const noexcept {
		return *reinterpret_cast< void*** >( &m_entity->renderable( ) );
	}

	// every temporary model shares the game's table, so one copy does for all we make. the entity has it from here on.
	bool PlayerModel::copy_table( ) {
		void**& table = renderable_table( );
		m_game_table  = table;

		std::copy_n( table - type_words, renderable_words, m_table_copy );
		table = m_table_copy + type_words;

		const sdk::IClientRenderable& renderable = m_entity->renderable( );
		const Module                  client     = sdk::client( );

		return m_DrawModel.install_in_object< &DrawModel >( &renderable.DrawModel, client ) &&
		       m_GetClientModelRenderable.install_in_object< &GetClientModelRenderable >(
		           &renderable.GetClientModelRenderable, client );
	}

	bool PlayerModel::make_untextured( ) {
		if( !m_game_table && !copy_table( ) )
			return false;

		// another table than the one copied is left alone.
		void**&      table = renderable_table( );
		void** const ours  = m_table_copy + type_words;
		if( table != m_game_table && table != ours )
			return false;

		table = ours;
		return true;
	}

	// done before the game frees the model or the client goes.
	void PlayerModel::make_textured( ) {
		void**& table = renderable_table( );
		if( table == m_table_copy + type_words )
			table = m_game_table;
	}

	// -- showing it --

	bool PlayerModel::alive( ) const noexcept {
		sdk::CTempEnts* models = m_temp_models ? *m_temp_models : nullptr;
		if( !m_entity || !models )
			return false;

		// in the game's list, and still marked as ours?
		const sdk::CUtlLinkedList& list = models->m_TempEnts( );
		const auto*                nodes =
		    reinterpret_cast< const sdk::UtlLinkedListElem_t< sdk::C_LocalTempEntity* >* >( list.m_pMemory );

		for( std::uint16_t node = list.m_Head; nodes && node != sdk::invalid_list_index; node = nodes[ node ].m_Next ) {
			if( nodes[ node ].m_Element == m_entity )
				return m_entity->die( ) == our_time;
		}

		return false;
	}

	const void* PlayerModel::model_for( const sdk::C_BaseAnimating* player, robot_t robot ) {
		// the player's own.
		const int   index = player ? player->m_nModelIndex( ) : 0;
		const void* model = index > 0 ? m_model_info->GetModel( index ) : nullptr;

		m_default = !model;
		if( !m_default )
			return model;

		// else the robot's, when the level has it loaded.
		const int known = m_model_info->GetModelIndex( default_player_model( robot ) );
		return known > 0 ? m_model_info->GetModel( known ) : nullptr;
	}

	void PlayerModel::find_sequences( ) {
		// a model gets the numbers of its activities the first time the game picks an animation by one. until then
		// LookupSequence finds none of them.
		sdk::C_BaseAnimating::SelectWeightedSequence( m_entity, sdk::ACT_RESET );

		for( std::size_t animation = 0; animation < player_animation_count; ++animation )
			m_sequences[ animation ] = find_sequence( m_entity, animation_names[ animation ] );

		// for one that the model doesn't have it stands still, or does the first thing it can.
		m_missing = static_cast< std::size_t >( std::count( std::begin( m_sequences ), std::end( m_sequences ), -1 ) );
		if( m_missing == player_animation_count )
			return;

		const int stands = *std::find_if( std::begin( m_sequences ), std::end( m_sequences ),
		                                  []( int sequence ) { return sequence >= 0; } );
		std::replace( std::begin( m_sequences ), std::end( m_sequences ), -1, stands );
	}

	// the game sets a parameter by its name, but doesn't say which one that is: the one that differs between -1 and 1.
	PlayerModel::pose_parameter_t PlayerModel::find_pose_parameter( const char* name ) {
		sdk::C_BaseAnimating::pose_parameters_t& parameters = m_entity->m_flPoseParameter( );

		sdk::C_BaseAnimating::ScriptSetPoseParameter( m_entity, name, -1.0f );
		const sdk::C_BaseAnimating::pose_parameters_t backward = parameters;
		sdk::C_BaseAnimating::ScriptSetPoseParameter( m_entity, name, 1.0f );

		for( std::size_t index = 0; index < parameters.size( ); ++index ) {
			if( parameters[ index ] != backward[ index ] )
				return { &parameters[ index ], backward[ index ], parameters[ index ] };
		}

		return { };
	}

	bool PlayerModel::spawn( const void* model, const vector_t& position, const vector_t& angles ) {
		// a temporary model that stands still and is marked as ours.
		const vector_t still{ };
		m_entity = ( *m_temp_models )->SpawnTempModel( model, position, angles, still, 1.0f, sdk::FTENT_NEVERDIE );
		m_model  = model;
		if( !m_entity )
			return false;

		m_entity->die( ) = our_time;

		if( !make_untextured( ) ) {
			hide( );
			return false;
		}

		if( sdk::IClientAlphaProperty* alpha = m_entity->GetClientAlphaProperty( ) )
			alpha->SetRenderFX( sdk::kRenderFxNone, sdk::kRenderTransTexture, ( std::numeric_limits< float >::max )( ), 0.0f );

		find_sequences( );
		m_move_x = find_pose_parameter( "move_x" );
		m_move_y = find_pose_parameter( "move_y" );
		return true;
	}

	void PlayerModel::tint( std::uint32_t colour ) {
		sdk::C_BaseAnimating::colour_t& channels = m_entity->m_clrRender( );

		for( int channel = 0; channel < 3; ++channel )
			channels[ channel ] = static_cast< std::uint8_t >( colour >> ( 16 - channel * 8 ) );

		// the alpha goes through the alpha property, so the game draws the model with the see-through ones. the
		// material is half alpha itself, so it is doubled; below 255 the model stays in the see-through pass, which
		// draws it through DrawModel.
		const unsigned doubled = std::min( 254u, ( colour >> 24 ) * 2u );
		set_alpha( static_cast< std::uint8_t >( doubled ) );
	}

	void PlayerModel::set_alpha( std::uint8_t alpha ) {
		if( sdk::IClientAlphaProperty* property = m_entity->GetClientAlphaProperty( ) )
			property->SetAlphaModulation( alpha );
	}

	bool PlayerModel::show( const player_pose_t& pose, const sdk::C_BaseAnimating* player, robot_t robot ) {
		if( !installed( ) || !*m_temp_models )
			return false;

		const void* model = model_for( player, robot );
		if( !model ) {
			hide( );
			return false;
		}

		// a new one when the game took ours away or the model to show changed.
		const vector_t angles{ 0.0f, pose.m_yaw, 0.0f };

		if( !alive( ) || model != m_model ) {
			hide( );

			if( !spawn( model, pose.m_position, angles ) )
				return false;
		}

		// without one animation the model could only stand there with its arms out: the figure is drawn in its place.
		if( m_missing == player_animation_count ) {
			set_alpha( 0 );
			return false;
		}

		// where it stands and what it does.
		sdk::C_BaseEntity::SetAbsOrigin( m_entity, pose.m_position );
		sdk::C_BaseEntity::SetAbsAngles( m_entity, angles );
		sdk::C_BaseAnimating::SetSequence( m_entity, m_sequences[ static_cast< std::size_t >( pose.m_animation ) ] );
		sdk::C_BaseAnimating::SetCycle( m_entity, pose.m_cycle );

		m_move_x.set( pose.m_move_x );
		m_move_y.set( pose.m_move_y );

		tint( pose.m_colour );
		return true;
	}

	const char* PlayerModel::note( ) const noexcept {
		if( !m_entity )
			return "";

		if( m_missing == player_animation_count )
			return "; the player's model has none of a player's animations";

		if( m_missing > 0 )
			return "; the player's model lacks some of a player's animations and stands still for them";

		return m_default ? "; with the game's own model, the player's isn't known" : "";
	}

	// the game takes it away on its next unpaused frame; until then it is invisible.
	void PlayerModel::hide( ) {
		if( installed( ) && alive( ) ) {
			make_textured( );
			m_entity->die( ) = 0.0f;
			set_alpha( 0 );
		}

		m_entity = nullptr;
		m_model  = nullptr;
	}

}

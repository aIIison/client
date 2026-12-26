#include "player_model.h"

#include "client/entities.h"
#include "client/renderable.h"
#include "engine/models.h"
#include "materialsystem/material_system.h"

#include <algorithm>
#include <limits>

namespace p2sr {

	namespace {
		// a temporary model the game never takes away by itself: until its time of death is 0
		// (docs/re/ghost.md). the time given here also marks it as ours.
		constexpr int   keep_until_dead{ 0x400000 };
		constexpr float our_time{ 1048577.0f };

		// the normal render mode ignores alpha; the see-through one doesn't.
		constexpr int see_through_mode{ 2 };

		// the player models' pose parameters that the animations blend by. each is kept as 0 to 1 over its range of -1
		// to 1.
		constexpr std::size_t move_y_parameter{ 4 };
		constexpr std::size_t move_x_parameter{ 5 };

		// the animations by name; the second is another model's name for it.
		constexpr const char* animation_names[][ 2 ]{
		    { "portalgun_standing_idle", nullptr },
		    { "portalgun_run", nullptr },
		    { "portalgun_crouch_idle", nullptr },
		    { "portalgun_crouchWalk", nullptr },
		    { "portalgun_jump_float", "portalgun_jumpfloat" },
		};
		static_assert( sizeof( animation_names ) / sizeof( animation_names[ 0 ] ) ==
		               static_cast< std::size_t >( player_animation_t::count ) );

		// the game's own untextured, see-through material: UnlitGeneric in white at half alpha, tinted by the
		// model's colour and alpha (docs/re/ghost.md).
		constexpr const char* ghost_material{ "debug/debugtranslucentsinglecolor" };
		constexpr const char* model_textures{ "Model textures" };

		// what our copy of a renderable's table draws with. one player model is drawn at a time, on the game thread.
		struct untextured_draw_t {
			sdk::IVModelRender* m_model_render{ };
			sdk::IMaterial*     m_material{ };
		};

		untextured_draw_t untextured_draw;

		// everything the model is posed with.
		bool poses_found( ) {
			return &sdk::C_BaseEntity::SetAbsOrigin && &sdk::C_BaseEntity::SetAbsAngles &&
			       &sdk::C_BaseAnimating::LookupSequence && &sdk::C_BaseAnimating::SetSequence &&
			       &sdk::C_BaseAnimating::SetCycle;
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
		sdk::IMaterial* material = sources.m_material_system->FindMaterial( ghost_material, model_textures, false,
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
		constexpr auto count = static_cast< std::size_t >( player_animation_t::count );

		for( std::size_t animation = 0; animation < count; ++animation ) {
			const auto& names = animation_names[ animation ];
			int&        found = m_sequences[ animation ];

			found = sdk::C_BaseAnimating::LookupSequence( m_entity, names[ 0 ] );
			if( found < 0 && names[ 1 ] )
				found = sdk::C_BaseAnimating::LookupSequence( m_entity, names[ 1 ] );

			// a model without it stands.
			if( found < 0 )
				found = animation > 0 ? m_sequences[ 0 ] : 0;
		}
	}

	bool PlayerModel::spawn( const void* model, const vector_t& position, const vector_t& angles ) {
		// a temporary model that stands still and is marked as ours.
		const vector_t still{ };
		m_entity = ( *m_temp_models )->SpawnTempModel( model, position, angles, still, 1.0f, keep_until_dead );
		m_model  = model;
		if( !m_entity )
			return false;

		m_entity->die( ) = our_time;

		if( !make_untextured( ) ) {
			hide( );
			return false;
		}

		// the render mode that its alpha counts in.
		if( sdk::IClientAlphaProperty* alpha = m_entity->GetClientAlphaProperty( ) )
			alpha->SetRenderFX( 0, see_through_mode, ( std::numeric_limits< float >::max )( ), 0.0f );

		find_sequences( );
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

		if( sdk::IClientAlphaProperty* alpha = m_entity->GetClientAlphaProperty( ) )
			alpha->SetAlphaModulation( static_cast< std::uint8_t >( doubled ) );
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

		// where it stands and what it does.
		sdk::C_BaseEntity::SetAbsOrigin( m_entity, pose.m_position );
		sdk::C_BaseEntity::SetAbsAngles( m_entity, angles );
		sdk::C_BaseAnimating::SetSequence( m_entity, m_sequences[ static_cast< std::size_t >( pose.m_animation ) ] );
		sdk::C_BaseAnimating::SetCycle( m_entity, pose.m_cycle );

		auto& parameters               = m_entity->m_flPoseParameter( );
		parameters[ move_x_parameter ] = pose.m_move_x * 0.5f + 0.5f;
		parameters[ move_y_parameter ] = pose.m_move_y * 0.5f + 0.5f;

		tint( pose.m_colour );
		return true;
	}

	// the game takes it away on its next unpaused frame; until then it is invisible.
	void PlayerModel::hide( ) {
		if( installed( ) && alive( ) ) {
			make_textured( );
			m_entity->die( ) = 0.0f;

			if( sdk::IClientAlphaProperty* alpha = m_entity->GetClientAlphaProperty( ) )
				alpha->SetAlphaModulation( 0 );
		}

		m_entity = nullptr;
		m_model  = nullptr;
	}

}

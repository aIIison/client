#include "player_model.h"

#include "address.h"
#include "bridge/coop_logic.h"
#include "engine_signatures.h"
#include "interfaces/engine.h"
#include "interfaces/materials.h"
#include "interfaces/temp_models.h"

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

		using draw_model_fn_t = int( P2SR_THISCALL* )( void* self, int flags, const void* instance );

		// what our copy of the renderable vtable draws with. one player model is drawn at a time, on the game thread.
		struct untextured_draw_t {
			draw_model_fn_t     m_original{ };
			sdk::IVModelRender* m_model_render{ };
			sdk::IMaterial*     m_material{ };
		};

		untextured_draw_t untextured_draw;

		// IClientRenderable::DrawModel in our copy: the game's own, with every material the model has replaced by ours.
		int P2SR_THISCALL_HOOK DrawUntextured( void* self P2SR_EDX, int flags, const void* instance ) {
			const untextured_draw_t& draw = untextured_draw;
			draw.m_model_render->ForcedMaterialOverride( draw.m_material, 0 );
			const int drawn = draw.m_original( self, flags, instance );
			draw.m_model_render->ForcedMaterialOverride( nullptr, 0 );

			return drawn;
		}

		// IClientRenderable::GetClientModelRenderable in our copy. without one the game draws the model alone through
		// DrawModel, never in a batch of models (docs/re/ghost.md).
		void* P2SR_THISCALL_HOOK NoModelRenderable( void* P2SR_EDX ) {
			return nullptr;
		}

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

	// -- install --

	bool PlayerModel::find_calls( const Module& client, Address pose_entity,
	                              const game::engine_signatures_t& signatures ) {
		// the functions the pose is set with: the targets of the calls in pose_entity.
		const Address set_origin      = call_in( client, pose_entity.add( signatures.xref_pose_entity_set_origin ) );
		const Address set_angles      = call_in( client, pose_entity.add( signatures.xref_pose_entity_set_angles ) );
		const Address lookup_sequence = call_in( client,
		                                         pose_entity.add( signatures.xref_pose_entity_lookup_sequence ) );
		const Address set_sequence    = call_in( client, pose_entity.add( signatures.xref_pose_entity_set_sequence ) );
		const Address set_cycle       = call_in( client, pose_entity.add( signatures.xref_pose_entity_set_cycle ) );

		m_set_origin      = set_origin.as< set_vector_fn_t >( );
		m_set_angles      = set_angles.as< set_vector_fn_t >( );
		m_lookup_sequence = lookup_sequence.as< lookup_sequence_fn_t >( );
		m_set_sequence    = set_sequence.as< set_sequence_fn_t >( );
		m_set_cycle       = set_cycle.as< set_cycle_fn_t >( );

		// every one of them, or the model can't be posed.
		return m_set_origin && m_set_angles && m_lookup_sequence && m_set_sequence && m_set_cycle;
	}

	bool PlayerModel::find_fields( const sdk::ClientClass* classes ) {
		const sdk::ClientClass* animating = find_client_class( classes, "CBaseAnimating" );
		const sdk::RecvTable*   table     = animating ? animating->m_pRecvTable : nullptr;

		m_model_index     = recv_prop_offset( table, "m_nModelIndex" );
		m_render_colour   = recv_prop_offset( table, "m_clrRender" );
		m_pose_parameters = recv_prop_offset( table, "m_flPoseParameter" );

		return m_model_index.known( ) && m_render_colour.known( ) && m_pose_parameters.known( );
	}

	bool PlayerModel::find_renderable( const game::engine_signatures_t& signatures ) noexcept {
		const std::size_t slots = signatures.renderable_slots;
		if( !signatures.temp_model_renderable || !slots || !signatures.renderable_model_renderable_slot )
			return false;

		// the vtable, with what is in front of it, has to fit the copy, and both slots replaced have to be in it.
		if( signatures.renderable_vtable_prefix + slots > max_renderable_words )
			return false;

		if( signatures.renderable_draw_model_slot >= slots || signatures.renderable_model_renderable_slot >= slots )
			return false;

		m_renderable            = signatures.temp_model_renderable;
		m_renderable_slots      = slots;
		m_renderable_prefix     = signatures.renderable_vtable_prefix;
		m_draw_model_slot       = signatures.renderable_draw_model_slot;
		m_model_renderable_slot = signatures.renderable_model_renderable_slot;
		m_game_renderable       = nullptr;

		return true;
	}

	bool PlayerModel::install( const portal2_modules_t& modules, const game::engine_signatures_t& signatures,
	                           const sources_t& sources, const char*& problem ) {
		problem = nullptr;

		if( installed( ) )
			return false;

		if( !sources.m_model_info || !signatures.model_info_get_model_index_slot || !signatures.temp_models ||
		    !signatures.pose_entity ) {
			problem = "ghost: the player model isn't known on this OS; the ghost is drawn as a plain figure";
			return false;
		}

		// the game's temporary models, and the function that poses an entity, whose calls are the ones used here.
		const Address temp_models = modules.m_client.find( signatures.temp_models );
		const Address pose_entity = modules.m_client.find( signatures.pose_entity );
		if( !temp_models || !pose_entity ) {
			problem = "ghost: the game's temporary models weren't found; the ghost is drawn as a plain figure";
			return false;
		}

		if( !find_calls( modules.m_client, pose_entity, signatures ) ) {
			problem = "ghost: the game's animation calls weren't found; the ghost is drawn as a plain figure";
			return false;
		}

		if( !find_fields( sources.m_classes ) ) {
			problem = "ghost: the client's model fields weren't found; the ghost is drawn as a plain figure";
			return false;
		}

		// drawn untextured, or not at all.
		if( !sources.m_model_render || !sources.m_material_system || !find_renderable( signatures ) ) {
			problem = "ghost: drawing the player model untextured isn't known on this OS; the ghost is drawn as a "
			          "plain figure";

			return false;
		}

		sdk::IMaterial* material = sources.m_material_system->FindMaterial( ghost_material, model_textures, false,
		                                                                    nullptr );
		if( !material ) {
			problem = "ghost: the game's untextured material wasn't found; the ghost is drawn as a plain figure";
			return false;
		}

		material->IncrementReferenceCount( );
		m_material      = material;
		untextured_draw = { nullptr, sources.m_model_render, material };

		// setting this last makes it installed.
		m_model_info  = sources.m_model_info;
		m_temp_models = temp_models.operand< sdk::CTempEnts** >( signatures.xref_temp_models_global );

		return true;
	}

	void PlayerModel::remove( ) {
		hide( );
		m_temp_models = nullptr;

		if( m_material )
			m_material->DecrementReferenceCount( );

		m_material      = nullptr;
		untextured_draw = { };
	}

	// -- the renderable vtable --

	void**& PlayerModel::renderable_vtable( ) const noexcept {
		return *reinterpret_cast< void*** >( reinterpret_cast< std::uint8_t* >( m_entity ) + m_renderable );
	}

	bool PlayerModel::make_untextured( ) {
		void**& vtable = renderable_vtable( );

		// every temporary model shares the game's vtable, so it is copied once, with the type data in front of it. only
		// DrawModel and GetClientModelRenderable change.
		if( !m_game_renderable ) {
			void** const words = vtable - m_renderable_prefix;

			for( std::size_t word = 0; word < m_renderable_prefix + m_renderable_slots; ++word )
				m_renderable_copy[ word ] = words[ word ];

			m_game_renderable          = vtable;
			untextured_draw.m_original = reinterpret_cast< draw_model_fn_t >( vtable[ m_draw_model_slot ] );

			void** const copy               = m_renderable_copy + m_renderable_prefix;
			copy[ m_draw_model_slot ]       = reinterpret_cast< void* >( &DrawUntextured );
			copy[ m_model_renderable_slot ] = reinterpret_cast< void* >( &NoModelRenderable );
		}

		// another vtable than the one copied is left alone.
		if( vtable != m_game_renderable )
			return false;

		vtable = m_renderable_copy + m_renderable_prefix;
		return true;
	}

	// done before the game frees the model or the client goes.
	void PlayerModel::make_textured( ) {
		void**& vtable = renderable_vtable( );
		if( vtable == m_renderable_copy + m_renderable_prefix )
			vtable = m_game_renderable;
	}

	// -- showing it --

	bool PlayerModel::alive( ) const noexcept {
		sdk::CTempEnts* models = m_temp_models ? *m_temp_models : nullptr;
		if( !m_entity || !models )
			return false;

		// in the game's list, and still marked as ours?
		const CUtlLinkedList& list = models->m_TempEnts( );
		const auto* nodes = reinterpret_cast< const UtlLinkedListElem_t< sdk::C_LocalTempEntity* >* >( list.m_pMemory );

		for( std::uint16_t node = list.m_Head; nodes && node != invalid_list_index; node = nodes[ node ].m_Next ) {
			if( nodes[ node ].m_Element == m_entity )
				return m_entity->die( ) == our_time;
		}

		return false;
	}

	const void* PlayerModel::model_for( const void* player, robot_t robot ) {
		// the player's own.
		const int   index = player ? m_model_index.of( player ) : 0;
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

			found = m_lookup_sequence( m_entity, names[ 0 ] );
			if( found < 0 && names[ 1 ] )
				found = m_lookup_sequence( m_entity, names[ 1 ] );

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
			alpha->SetRenderFX( 0, see_through_mode, std::numeric_limits< float >::max( ), 0.0f );

		find_sequences( );
		return true;
	}

	void PlayerModel::tint( std::uint32_t colour ) {
		colour_t& channels = m_render_colour.of( m_entity );

		for( int channel = 0; channel < 3; ++channel )
			channels[ channel ] = static_cast< std::uint8_t >( colour >> ( 16 - channel * 8 ) );

		// the alpha goes through the alpha property, so the game draws the model with the see-through ones. the
		// material is half alpha itself, so it is doubled; below 255 the model stays in the see-through pass, which
		// draws it through DrawModel.
		const unsigned doubled = std::min( 254u, ( colour >> 24 ) * 2u );

		if( sdk::IClientAlphaProperty* alpha = m_entity->GetClientAlphaProperty( ) )
			alpha->SetAlphaModulation( static_cast< std::uint8_t >( doubled ) );
	}

	bool PlayerModel::show( const player_pose_t& pose, const void* player, robot_t robot ) {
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
		m_set_origin( m_entity, pose.m_position );
		m_set_angles( m_entity, angles );
		m_set_sequence( m_entity, m_sequences[ static_cast< std::size_t >( pose.m_animation ) ] );
		m_set_cycle( m_entity, pose.m_cycle );

		pose_parameters_t& parameters  = m_pose_parameters.of( m_entity );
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

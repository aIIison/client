#include "engine_bridge.h"

#include "engine_signatures.h"

#include <cstring>
#include <limits>

// the server's entities for the features: reads, places, traces.

namespace p2sr {
	bool EngineBridge::teleport( std::int32_t player, const vector_t* position, const vector_t* angles,
	                             const vector_t* velocity ) {
		// the server has to run here; a coop guest's partner owns it.
		if( m_hooks_removed || !m_server_active || m_game_state->m_coop_role == coop_role_t::guest ||
		    !m_signatures->base_entity_teleport_slot )
			return false;

		sdk::CBasePlayer* entity = player_entity( player );
		if( !entity )
			return false;

		entity->Teleport( position, angles, velocity, true );
		return true;
	}

	bool EngineBridge::place_player( std::int32_t player, const vector_t& position, const vector_t& velocity ) {
		if( m_hooks_removed || !m_server_active || m_game_state->m_coop_role == coop_role_t::guest ||
		    !m_set_abs_origin || !m_set_abs_velocity )
			return false;

		void* entity = player_entity( player );
		if( !entity )
			return false;

		m_set_abs_origin( entity, position );
		m_set_abs_velocity( entity, velocity );

		return true;
	}

	bool EngineBridge::set_server_global( const char* name, std::int32_t counter ) {
		if( m_hooks_removed || !m_server_active || m_game_state->m_coop_role == coop_role_t::guest || !m_global_index ||
		    !m_global_counter )
			return false;

		const std::int32_t index = m_global_index( name );
		if( index < 0 )
			return false;

		m_global_counter( index, counter );
		return true;
	}

	bool EngineBridge::server_entity( std::int32_t index, server_entity_t& entity ) const noexcept {
		const sdk::server_globals_t* globals = m_server_globals;
		if( m_hooks_removed || !m_server_active || !globals || m_game_state->m_coop_role == coop_role_t::guest )
			return false;

		sdk::CBaseEntity* found = sdk::edict_entity( *globals, index );
		if( !found )
			return false;

		entity            = { };
		entity.m_class    = found->m_iClassname( );
		entity.m_name     = found->m_iName( );
		entity.m_position = found->m_vecAbsOrigin( );
		entity.m_angles   = found->m_angAbsRotation( );
		entity.m_velocity = found->m_vecAbsVelocity( );

		if( !entity.m_class )
			return false;

		portal_fields( found, entity );
		return true;
	}

	bool EngineBridge::server_entity_field( std::int32_t index, const char* field,
	                                        std::int64_t& value ) const noexcept {
		const sdk::server_globals_t* globals = m_server_globals;
		if( m_hooks_removed || !m_server_active || !globals || m_game_state->m_coop_role == coop_role_t::guest ||
		    !field || !m_signatures || m_signatures->base_entity_get_data_desc_map_slot == 0 )
			return false;

		sdk::CBaseEntity* entity = sdk::edict_entity( *globals, index );
		if( !entity )
			return false;

		sdk::field_type_t type{ };
		std::ptrdiff_t    offset{ };
		if( !m_entity_fields.find( entity->GetDataDescMap( ), field, type, offset ) ||
		    !entity_field_value( entity, type, offset, value ) )
			return false;

		// a handle outlives its entity, and the entity's index may be another's by now.
		if( type == sdk::field_type_t::ehandle_type && value >= 0 &&
		    m_signatures->handle_entity_get_ref_ehandle_slot != 0 ) {
			sdk::CBaseEntity* const named = sdk::edict_entity( *globals, static_cast< std::int32_t >( value ) );
			if( !named || reinterpret_cast< sdk::IHandleEntity* >( named )->GetRefEHandle( ) !=
			                  *reinterpret_cast< const std::uint32_t* >(
			                      reinterpret_cast< const std::uint8_t* >( entity ) + offset ) )
				value = -1;
		}

		return true;
	}

	bool EngineBridge::paint_at( const vector_t& place, std::int32_t& power ) const noexcept {
		if( m_hooks_removed || !m_server_active || m_game_state->m_coop_role == coop_role_t::guest ||
		    !m_engine_server || !m_model_info || !m_signatures ||
		    m_signatures->engine_server_sphere_trace_paint_surface_slot == 0 )
			return false;

		// the world's model is the first the map precaches.
		const void* world = m_model_info->GetModel( 1 );
		if( !world )
			return false;

		// balls down from the feet, each a hull wide where it meets a floor:
		// the first floor met is the one under place.
		constexpr float    radius{ 24.0f };
		constexpr float    step{ 16.0f };
		constexpr vector_t up{ 0.0f, 0.0f, 1.0f };

		for( float below = 0.0f; below <= 72.0f; below += step ) {
			m_paint_colors.m_Size = 0;  // the engine empties it only where it has a paint map
			m_engine_server->SphereTracePaintSurface( world, { place.m_x, place.m_y, place.m_z - below }, up, radius,
			                                          m_paint_colors );
			if( m_paint_colors.m_Size <= 0 )
				continue;

			// the most texels of a gel, as the player's movement picks it.
			std::int32_t counts[ 4 ]{ };

			for( int at = 0; at < m_paint_colors.m_Size; ++at ) {
				if( m_paint_colors.m_pMemory[ at ] < 4 )
					++counts[ m_paint_colors.m_pMemory[ at ] ];
			}

			power = 4;

			for( std::int32_t gel = 0, most = 0; gel < 4; ++gel ) {
				if( counts[ gel ] > most ) {
					most  = counts[ gel ];
					power = gel;
				}
			}

			return true;
		}

		power = 4;
		return true;
	}

	bool EngineBridge::sweep( const vector_t& from, const vector_t& to, const vector_t& mins, const vector_t& maxs,
	                          const std::int32_t* only, std::size_t count, std::int32_t skip,
	                          sweep_t& out ) const noexcept {
		sdk::IEngineTrace* trace = m_interfaces.engine_trace( );
		if( m_hooks_removed || !m_server_active || m_game_state->m_coop_role == coop_role_t::guest || !trace ||
		    !m_signatures || m_signatures->engine_trace_trace_ray_slot == 0 ||
		    m_signatures->handle_entity_get_ref_ehandle_slot == 0 )
			return false;

		SweepFilter  filter{ only, count, skip };
		sdk::trace_t met{ };
		trace->TraceRay( sweep_ray( from, to, mins, maxs ), sdk::mask_player_solid, &filter, met );
		out = { met.DidHit( ), met.startsolid, met.fraction,
		        met.m_pEnt ? handle_index( met.m_pEnt->GetRefEHandle( ) ) : -1 };

		return true;
	}

	bool EngineBridge::players_collide( ) const noexcept {
		return !m_player_avoidance || m_player_avoidance->value_integer( ) == 0;
	}

	// a portal's pair and number, a portal gun's pair and a player's weapon
	// (docs/re/portal_placement.md): the fields are found by name in
	// the class's data map, once, on both OSes.
	void EngineBridge::portal_fields( sdk::CBaseEntity* entity, server_entity_t& found ) const noexcept {
		const game::engine_signatures_t* names = m_signatures;
		if( !names || names->base_entity_get_data_desc_map_slot == 0 )
			return;

		const sdk::server_globals_t* globals = m_server_globals;

		for( std::int32_t number = 0; number < 2; ++number ) {
			if( player_entity( number ) == entity ) {
				const std::uint32_t weapon = static_cast< sdk::CBasePlayer* >( entity )->m_hActiveWeapon( );
				if( globals && sdk::edict_entity( *globals, handle_index( weapon ) ) )
					found.m_weapon = handle_index( weapon );

				return;
			}
		}

		if( std::strcmp( found.m_class, "prop_portal" ) == 0 ) {
			portal_fields_t& fields = m_portal_fields;
			if( !fields.m_looked ) {
				fields.m_looked           = true;
				const sdk::datamap_t* map = entity->GetDataDescMap( );
				fields.m_linkage          = field_offset( map, "m_iLinkageGroupID", sdk::field_type_t::character_type );
				fields.m_second           = field_offset( map, "m_bIsPortal2", sdk::field_type_t::boolean_type );
				fields.m_placed           = field_offset( map, "m_bActivated", sdk::field_type_t::boolean_type );
			}

			if( fields.m_linkage.known( ) && fields.m_second.known( ) && fields.m_placed.known( ) ) {
				found.m_linkage = fields.m_linkage.of( entity );
				found.m_second  = fields.m_second.of( entity ) != 0;
				found.m_placed  = fields.m_placed.of( entity ) != 0;
			}
		}
		else if( std::strcmp( found.m_class, "weapon_portalgun" ) == 0 ) {
			gun_fields_t& fields = m_gun_fields;
			if( !fields.m_looked ) {
				fields.m_looked  = true;
				fields.m_linkage = field_offset( entity->GetDataDescMap( ), "m_iPortalLinkageGroupID",
				                                 sdk::field_type_t::character_type );
			}

			if( fields.m_linkage.known( ) )
				found.m_linkage = fields.m_linkage.of( entity );
		}
	}

	bool EngineBridge::move_entity( std::int32_t index, const vector_t* position, const vector_t* angles,
	                                const vector_t* velocity ) {
		const sdk::server_globals_t* globals = m_server_globals;
		if( m_hooks_removed || !m_server_active || !globals || m_game_state->m_coop_role == coop_role_t::guest ||
		    !m_signatures->base_entity_teleport_slot )
			return false;

		sdk::CBaseEntity* entity = sdk::edict_entity( *globals, index );
		if( !entity )
			return false;

		entity->Teleport( position, angles, velocity, true );
		return true;
	}

	bool EngineBridge::map_entities( map_entities_t& entities, const char*& reason ) const {
		entities.m_entities.clear( );
		entities.m_outputs.clear( );
		reason = "";

		const game::engine_signatures_t* names = m_signatures;
		if( !names || names->base_entity_get_data_desc_map_slot == 0 ) {
			reason = "the server's entity fields aren't known on this build";
			return false;
		}

		const sdk::server_globals_t* globals = m_server_globals;
		if( !m_server_active || !globals || !globals->pEdicts || globals->maxEntities <= 0 ) {
			reason = m_role == coop_role_t::guest ? "a coop guest doesn't see the server's entities"
			                                      : "no map runs on the server";

			return false;
		}

		const void* outputs{ };

		// edict 0 is the world and the players follow it: neither is a trigger.
		for( std::int32_t index = 1 + globals->maxClients; index < globals->maxEntities; ++index ) {
			sdk::CBaseEntity* entity = sdk::edict_entity( *globals, index );
			if( !entity )
				continue;

			const sdk::datamap_t* map = entity->GetDataDescMap( );

			if( !outputs )
				outputs = output_operations( map );

			read_map_entity( entity, map, outputs, entities );
		}

		return true;
	}

	bool EngineBridge::set_player_damage( std::int32_t player, std::uint8_t mode ) {
		if( m_hooks_removed || !m_server_active || m_game_state->m_coop_role == coop_role_t::guest || !m_signatures ||
		    m_signatures->base_entity_get_data_desc_map_slot == 0 )
			return false;

		sdk::CBasePlayer* entity = player_entity( player );
		if( !entity )
			return false;

		const sdk::entity_field_t< std::uint8_t > damage{
		    field_offset( entity->GetDataDescMap( ), "m_takedamage", sdk::field_type_t::character_type ) };

		if( !damage.known( ) )
			return false;

		damage.of( entity ) = mode;
		return true;
	}

	bool EngineBridge::give_chapter_setup( bool betsrighter, bool fly, const char*& why ) {
		const game::engine_signatures_t* names = m_signatures;
		if( !names || names->base_entity_get_data_desc_map_slot == 0 ) {
			why = "the server's entity fields aren't known on this build";
			return false;
		}

		sdk::CBasePlayer* player = m_server_active ? player_entity( 0 ) : nullptr;
		if( !player ) {
			why = "no player on this game's server";
			return false;
		}

		const sdk::entity_field_t< float > gravity{
		    field_offset( player->GetDataDescMap( ), "m_flGravity", sdk::field_type_t::float_type ) };

		if( ( fly && !gravity.known( ) ) || ( betsrighter && !set_player_damage( 0, 0 ) ) ) {
			why = "the player's m_takedamage or m_flGravity wasn't found";
			return false;
		}

		if( fly )
			gravity.of( player ) = std::numeric_limits< float >::min( );

		return true;
	}
}

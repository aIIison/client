#include "engine_bridge.h"

#include "engine_signatures.h"

#include <cstring>
#include <limits>

// the server's entities for the features: reads, places, traces.

namespace p2sr {
	bool EngineBridge::server_here( ) const noexcept {
		// a coop guest's partner owns the server.
		return !m_hooks_removed && m_server_active && m_game_state->m_coop_role != coop_role_t::guest;
	}

	const sdk::CGlobalVars* EngineBridge::readable_server( ) const noexcept {
		return server_here( ) ? m_server_globals : nullptr;
	}

	bool EngineBridge::entity_fields_known( ) const noexcept {
		return m_signatures && m_signatures->base_entity_get_data_desc_map_slot != 0;
	}

	bool EngineBridge::teleport( std::int32_t player, const vector_t* position, const vector_t* angles,
	                             const vector_t* velocity ) {
		if( !server_here( ) || !m_signatures->base_entity_teleport_slot )
			return false;

		sdk::CBasePlayer* entity = player_entity( player );
		if( !entity )
			return false;

		entity->Teleport( position, angles, velocity, true );
		return true;
	}

	bool EngineBridge::place_player( std::int32_t player, const vector_t& position, const vector_t& velocity ) {
		if( !server_here( ) || !m_set_abs_origin || !m_set_abs_velocity )
			return false;

		void* entity = player_entity( player );
		if( !entity )
			return false;

		m_set_abs_origin( entity, position );
		m_set_abs_velocity( entity, velocity );

		return true;
	}

	bool EngineBridge::set_server_global( const char* name, std::int32_t counter ) {
		if( !server_here( ) || !m_global_index || !m_global_counter )
			return false;

		const std::int32_t index = m_global_index( name );
		if( index < 0 )
			return false;

		m_global_counter( index, counter );
		return true;
	}

	bool EngineBridge::server_entity( std::int32_t index, server_entity_t& entity ) const noexcept {
		const sdk::CGlobalVars* globals = readable_server( );
		if( !globals )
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
		const sdk::CGlobalVars* globals = readable_server( );
		if( !globals || !field || !entity_fields_known( ) )
			return false;

		sdk::CBaseEntity* entity = sdk::edict_entity( *globals, index );
		if( !entity )
			return false;

		sdk::fieldtype_t type{ };
		std::ptrdiff_t   offset{ };
		if( !m_entity_fields.find( entity->GetDataDescMap( ), field, type, offset ) ||
		    !entity_field_value( entity, type, offset, value ) )
			return false;

		// a handle outlives its entity, and the entity's index may be another's by now.
		const bool names_entity = type == sdk::fieldtype_t::ehandle_type && value >= 0;
		if( names_entity && m_signatures->handle_entity_get_ref_ehandle_slot != 0 ) {
			const auto* const   bytes  = reinterpret_cast< const std::uint8_t* >( entity );
			const std::uint32_t handle = *reinterpret_cast< const std::uint32_t* >( bytes + offset );

			auto* const named = reinterpret_cast< sdk::IHandleEntity* >(
			    sdk::edict_entity( *globals, static_cast< std::int32_t >( value ) ) );

			if( !named || named->GetRefEHandle( ) != handle )
				value = -1;
		}

		return true;
	}

	std::int32_t EngineBridge::most_painted( ) const noexcept {
		std::int32_t counts[ no_gel ]{ };

		for( int at = 0; at < m_paint_colors.m_Size; ++at ) {
			if( m_paint_colors.m_pMemory[ at ] < no_gel )
				++counts[ m_paint_colors.m_pMemory[ at ] ];
		}

		std::int32_t most = 0, found = no_gel;

		for( std::int32_t gel = 0; gel < no_gel; ++gel ) {
			if( counts[ gel ] > most ) {
				most  = counts[ gel ];
				found = gel;
			}
		}

		return found;
	}

	bool EngineBridge::paint_at( const vector_t& place, std::int32_t& power ) const noexcept {
		const bool traces = m_signatures && m_signatures->engine_server_sphere_trace_paint_surface_slot != 0;
		const bool ready  = m_engine_server && m_model_info;
		if( !server_here( ) || !traces || !ready )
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

			power = most_painted( );
			return true;
		}

		power = no_gel;
		return true;
	}

	bool EngineBridge::sweep( const vector_t& from, const vector_t& to, const vector_t& mins, const vector_t& maxs,
	                          const std::int32_t* only, std::size_t count, std::int32_t skip,
	                          sweep_t& out ) const noexcept {
		const bool known = m_signatures && m_signatures->engine_trace_trace_ray_slot != 0 &&
		                   m_signatures->handle_entity_get_ref_ehandle_slot != 0;
		sdk::IEngineTrace* trace = m_interfaces.engine_trace( );
		if( !server_here( ) || !known || !trace )
			return false;

		SweepFilter  filter{ only, count, skip };
		sdk::trace_t met{ };
		trace->TraceRay( sweep_ray( from, to, mins, maxs ), sdk::mask_player_solid, &filter, met );
		out = { met.DidHit( ), met.startsolid, met.fraction,
		        met.m_pEnt ? handle_index( met.m_pEnt->GetRefEHandle( ) ) : -1 };

		return true;
	}

	bool EngineBridge::players_collide( ) const noexcept {
		return !m_player_avoidance || m_player_avoidance->GetInt( ) == 0;
	}

	std::int32_t EngineBridge::weapon_of( sdk::CBasePlayer* player ) const noexcept {
		const std::int32_t weapon = handle_index( player->m_hActiveWeapon( ) );
		const bool         exists = m_server_globals && sdk::edict_entity( *m_server_globals, weapon );

		return exists ? weapon : -1;
	}

	void EngineBridge::read_portal( sdk::CBaseEntity* entity, server_entity_t& found ) const noexcept {
		portal_fields_t& fields = m_portal_fields;
		if( !fields.m_looked ) {
			fields.m_looked           = true;
			const sdk::datamap_t* map = entity->GetDataDescMap( );
			fields.m_linkage          = field_offset( map, "m_iLinkageGroupID", sdk::fieldtype_t::character_type );
			fields.m_second           = field_offset( map, "m_bIsPortal2", sdk::fieldtype_t::boolean_type );
			fields.m_placed           = field_offset( map, "m_bActivated", sdk::fieldtype_t::boolean_type );
		}

		if( !fields.m_linkage.known( ) || !fields.m_second.known( ) || !fields.m_placed.known( ) )
			return;

		found.m_linkage = fields.m_linkage.of( entity );
		found.m_second  = fields.m_second.of( entity ) != 0;
		found.m_placed  = fields.m_placed.of( entity ) != 0;
	}

	void EngineBridge::read_portal_gun( sdk::CBaseEntity* entity, server_entity_t& found ) const noexcept {
		gun_fields_t& fields = m_gun_fields;
		if( !fields.m_looked ) {
			fields.m_looked  = true;
			fields.m_linkage = field_offset( entity->GetDataDescMap( ), "m_iPortalLinkageGroupID",
			                                 sdk::fieldtype_t::character_type );
		}

		if( fields.m_linkage.known( ) )
			found.m_linkage = fields.m_linkage.of( entity );
	}

	// a portal's pair and number, a portal gun's pair and a player's weapon
	// (docs/re/portal_placement.md): the fields are found by name in
	// the class's data map, once, on both OSes.
	void EngineBridge::portal_fields( sdk::CBaseEntity* entity, server_entity_t& found ) const noexcept {
		if( !entity_fields_known( ) )
			return;

		for( std::int32_t number = 0; number < 2; ++number ) {
			if( player_entity( number ) == entity ) {
				found.m_weapon = weapon_of( static_cast< sdk::CBasePlayer* >( entity ) );
				return;
			}
		}

		if( std::strcmp( found.m_class, "prop_portal" ) == 0 )
			read_portal( entity, found );
		else if( std::strcmp( found.m_class, "weapon_portalgun" ) == 0 )
			read_portal_gun( entity, found );
	}

	bool EngineBridge::move_entity( std::int32_t index, const vector_t* position, const vector_t* angles,
	                                const vector_t* velocity ) {
		const sdk::CGlobalVars* globals = readable_server( );
		if( !globals || !m_signatures->base_entity_teleport_slot )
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

		if( !entity_fields_known( ) ) {
			reason = "the server's entity fields aren't known on this build";
			return false;
		}

		const sdk::CGlobalVars* globals = m_server_globals;
		const bool              edicts  = globals && globals->pEdicts && globals->maxEntities > 0;
		if( !m_server_active || !edicts ) {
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

	bool EngineBridge::player_noclips( std::int32_t player, bool& on ) {
		if( !server_here( ) || !entity_fields_known( ) )
			return false;

		sdk::CBasePlayer* entity = player_entity( player );
		if( !entity )
			return false;

		// every player is the same class: looked for once, with the first one.
		if( !m_move_type_looked ) {
			m_move_type_looked = true;
			m_move_type = field_offset( entity->GetDataDescMap( ), "m_MoveType", sdk::fieldtype_t::character_type );
		}

		if( !m_move_type.known( ) )
			return false;

		on = m_move_type.of( entity ) == sdk::move_type_noclip;
		return true;
	}

	bool EngineBridge::set_player_damage( std::int32_t player, std::uint8_t mode ) {
		if( !server_here( ) || !entity_fields_known( ) )
			return false;

		sdk::CBasePlayer* entity = player_entity( player );
		if( !entity )
			return false;

		const sdk::entity_field_t< std::uint8_t > damage{
		    field_offset( entity->GetDataDescMap( ), "m_takedamage", sdk::fieldtype_t::character_type ) };

		if( !damage.known( ) )
			return false;

		damage.of( entity ) = mode;
		return true;
	}

	bool EngineBridge::give_chapter_setup( bool betsrighter, bool fly, const char*& why ) {
		if( !entity_fields_known( ) ) {
			why = "the server's entity fields aren't known on this build";
			return false;
		}

		sdk::CBasePlayer* player = m_server_active ? player_entity( 0 ) : nullptr;
		if( !player ) {
			why = "no player on this game's server";
			return false;
		}

		const sdk::entity_field_t< float > gravity{
		    field_offset( player->GetDataDescMap( ), "m_flGravity", sdk::fieldtype_t::float_type ) };

		const bool no_gravity = fly && !gravity.known( );
		if( no_gravity || ( betsrighter && !set_player_damage( 0, 0 ) ) ) {
			why = "the player's m_takedamage or m_flGravity wasn't found";
			return false;
		}

		if( fly )
			gravity.of( player ) = std::numeric_limits< float >::min( );

		return true;
	}
}

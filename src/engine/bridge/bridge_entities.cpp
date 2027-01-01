#include "engine_bridge.h"
#include "server/portal_player.h"

#include "engine/trace.h"
#include "server/edict.h"
#include "server/global_state.h"
#include "unhurt_robots.h"

#include <cstring>
#include <limits>

// the server's entities for the features: reads, places, traces.

namespace p2sr {
	namespace {
		constexpr const char* fields_unknown{ "the server's entity fields aren't known on this build" };

		// a portal's pair and number, and whether it is placed (docs/re/portal_placement.md).
		void read_portal( sdk::CProp_Portal& portal, server_entity_t& found ) noexcept {
			portal.find_fields( );
			if( !sdk::CProp_Portal::fields( ).pair_known( ) )
				return;

			found.m_linkage = portal.m_iLinkageGroupID( );
			found.m_second  = portal.m_bIsPortal2( );
			found.m_placed  = portal.m_bActivated( );
		}

		// the pair a portal gun fires.
		void read_portal_gun( sdk::CWeaponPortalgun& gun, server_entity_t& found ) noexcept {
			gun.find_fields( );
			if( sdk::CWeaponPortalgun::fields( ).m_iPortalLinkageGroupID.known( ) )
				found.m_linkage = gun.m_iPortalLinkageGroupID( );
		}

		// a floor button a robot can press: the ones for a cube or a ball let nobody else in.
		bool robot_button( const sdk::CBaseEntity& entity ) noexcept {
			const char* name = sdk::CBaseEntity::fields( ).names_known( ) ? entity.m_iClassname( ) : nullptr;
			if( !name )
				return false;

			return std::strcmp( name, "prop_floor_button" ) == 0 ||
			       std::strcmp( name, "prop_under_floor_button" ) == 0;
		}

		// what a box meets of what a filter lets it, against what stops a player.
		sweep_t trace_box( sdk::IEngineTrace& trace, const sdk::Ray_t& ray, sdk::ITraceFilter& filter ) noexcept {
			sdk::trace_t met{ };
			trace.TraceRay( ray, sdk::MASK_PLAYERSOLID, &filter, met );

			return { met.DidHit( ), met.startsolid, met.fraction,
			         met.m_pEnt ? handle_index( met.m_pEnt->GetRefEHandle( ) ) : -1 };
		}
	}

	bool EngineBridge::server_here( ) const noexcept {
		// a coop guest's partner owns the server.
		return !m_hooks_removed && m_server_active && m_game_state->m_coop_role != coop_role_t::guest;
	}

	const sdk::CGlobalVars* EngineBridge::readable_server( ) const noexcept {
		return server_here( ) ? m_server_globals : nullptr;
	}

	const sdk::CGlobalVars* EngineBridge::loaded_server( ) const noexcept {
		if( m_hooks_removed || !m_level.loaded( ) )
			return nullptr;

		// neither a coop guest nor a demo has a server of its own.
		const bool elsewhere = m_role == coop_role_t::guest || m_game_state->m_demo_playback;
		return elsewhere ? nullptr : m_server_globals;
	}

	bool EngineBridge::level_from_save( ) const noexcept {
		const sdk::CGlobalVars* globals = loaded_server( );
		return !globals || globals->eLoadType == sdk::MapLoad_LoadGame;
	}

	bool EngineBridge::fresh_level( ) const noexcept {
		const sdk::CGlobalVars* globals = loaded_server( );
		return globals && globals->eLoadType == sdk::MapLoad_NewGame;
	}

	const char* EngineBridge::level_began( ) const noexcept {
		const sdk::CGlobalVars* globals = loaded_server( );

		switch( globals ? globals->eLoadType : -1 ) {
		case sdk::MapLoad_NewGame:
			return "new_level";

		case sdk::MapLoad_LoadGame:
			return "save";

		case sdk::MapLoad_Transition:
			return "transition";

		default:
			return "unknown";
		}
	}

	bool EngineBridge::teleport( std::int32_t player, const vector_t* position, const vector_t* angles,
	                             const vector_t* velocity ) {
		sdk::CBasePlayer* entity = server_here( ) ? player_entity( player ) : nullptr;
		if( !entity )
			return false;

		entity->Teleport( position, angles, velocity, true );
		return true;
	}

	bool EngineBridge::place_player( std::int32_t player, const vector_t& position, const vector_t& velocity ) {
		if( !server_here( ) || !m_places_players )
			return false;

		sdk::CBasePlayer* entity = player_entity( player );
		if( !entity )
			return false;

		sdk::CBaseEntity::SetAbsOrigin( entity, position );
		sdk::CBaseEntity::SetAbsVelocity( entity, velocity );

		return true;
	}

	bool EngineBridge::player_held( std::int32_t player ) const noexcept {
		const sdk::CBasePlayer* entity = server_here( ) ? player_entity( player ) : nullptr;
		return entity && held_by_game( *m_server_globals, *entity );
	}

	bool EngineBridge::set_server_global( const char* name, std::int32_t counter ) {
		if( !server_here( ) || !m_sets_global_states )
			return false;

		const std::int32_t index = sdk::GlobalEntity_GetIndex( name );
		if( index < 0 )
			return false;

		sdk::GlobalEntity_SetCounter( index, counter );
		return true;
	}

	bool EngineBridge::server_entity( std::int32_t index, server_entity_t& entity ) const noexcept {
		const sdk::CGlobalVars* globals = readable_server( );
		if( !globals )
			return false;

		sdk::CBaseEntity* found = sdk::edict_entity( *globals, index );
		const auto&       known = sdk::CBaseEntity::fields( );
		if( !found || !known.names_known( ) || !known.place_known( ) )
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

	bool EngineBridge::server_has( const char* class_name ) const noexcept {
		const sdk::CGlobalVars* globals = loaded_server( );
		const std::int32_t      count   = globals ? globals->maxEntities : 0;

		for( std::int32_t index = 0; index < count; ++index ) {
			sdk::CBaseEntity* entity = sdk::edict_entity( *globals, index );

			// the first entity shows where the names are.
			if( !entity || !sdk::CBaseEntity::fields( ).names_known( ) )
				continue;

			const char* name = entity->m_iClassname( );
			if( name && std::strcmp( name, class_name ) == 0 )
				return true;
		}

		return false;
	}

	bool EngineBridge::server_entity_field( std::int32_t index, const char* field,
	                                        std::int64_t& value ) const noexcept {
		const sdk::CGlobalVars* globals = readable_server( );
		if( !globals || !field )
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
		if( type == sdk::FIELD_EHANDLE && value >= 0 ) {
			const std::uint32_t handle = sdk::entity_field_t< std::uint32_t >{ offset }.of( entity );

			if( !handle_entity( *globals, handle ) )
				value = -1;
		}

		return true;
	}

	bool EngineBridge::floor_button( std::int32_t index, floor_button_t& button ) {
		const sdk::CGlobalVars* globals = readable_server( );
		sdk::CBaseEntity* const entity  = globals ? sdk::edict_entity( *globals, index ) : nullptr;
		if( !entity || !robot_button( *entity ) )
			return false;

		// the trigger over its plate.
		auto* const plate = static_cast< sdk::CPropFloorButton* >( entity );
		plate->find_fields( );
		if( !sdk::CPropFloorButton::fields( ).m_hButtonTrigger.known( ) )
			return floor_buttons_unknown( );

		auto* const trigger = static_cast< sdk::CBaseTrigger* >( handle_entity( *globals, plate->m_hButtonTrigger( ) ) );
		if( !trigger )
			return false;

		// what is in it.
		trigger->find_fields( );
		if( !sdk::CBaseTrigger::fields( ).m_hTouchingEntities.known( ) )
			return floor_buttons_unknown( );

		const sdk::CUtlVector< std::uint32_t >& touching = trigger->m_hTouchingEntities( );

		button.m_count = touching.m_Size;
		button.m_first = touching.m_Size > 0 ? handle_index( touching.m_pMemory[ 0 ] ) : -1;

		return true;
	}

	// p2sr_status hears it once.
	bool EngineBridge::floor_buttons_unknown( ) noexcept {
		if( !m_buttons_unknown )
			add_problem( "engine bridge: what is on a floor button wasn't found; button sticks are off" );

		m_buttons_unknown = true;
		return false;
	}

	bool EngineBridge::tap_floor_button( std::int32_t index, std::int32_t player ) {
		const sdk::CGlobalVars* globals = readable_server( );
		sdk::CBaseEntity* const button  = globals ? sdk::edict_entity( *globals, index ) : nullptr;
		sdk::CBaseEntity* const robot   = globals ? player_entity( player ) : nullptr;
		if( !button || !robot )
			return false;

		// what they set off waits in the game's event queue, which the next tick empties in this order.
		const bool pressed  = sdk::CBaseEntity::AcceptInput( button, "PressIn", robot, robot, { }, 0 );
		const bool released = sdk::CBaseEntity::AcceptInput( button, "PressOut", robot, robot, { }, 0 );

		return pressed && released;
	}

	std::int32_t EngineBridge::most_painted( ) const noexcept {
		std::int32_t counts[ sdk::no_gel ]{ };

		for( int at = 0; at < m_paint_colors.m_Size; ++at ) {
			if( m_paint_colors.m_pMemory[ at ] < sdk::no_gel )
				++counts[ m_paint_colors.m_pMemory[ at ] ];
		}

		std::int32_t most = 0, found = sdk::no_gel;

		for( std::int32_t gel = 0; gel < sdk::no_gel; ++gel ) {
			if( counts[ gel ] > most ) {
				most  = counts[ gel ];
				found = gel;
			}
		}

		return found;
	}

	bool EngineBridge::paint_at( const vector_t& place, std::int32_t& power ) const noexcept {
		if( !server_here( ) || !m_engine_server || !m_model_info )
			return false;

		// the world's model is the first the map precaches.
		const void* world = m_model_info->GetModel( 1 );
		if( !world )
			return false;

		// balls down from the feet, each a hull wide where it meets a floor:
		// the first floor met is the one under place.
		constexpr float    radius{ 24.0f };
		constexpr float    step{ 16.0f };
		constexpr float    deepest{ 72.0f };
		constexpr vector_t up{ 0.0f, 0.0f, 1.0f };

		for( float below = 0.0f; below <= deepest; below += step ) {
			m_paint_colors.m_Size = 0;  // the engine empties it only where it has a paint map
			m_engine_server->SphereTracePaintSurface( world, { place.m_x, place.m_y, place.m_z - below }, up, radius,
			                                          m_paint_colors );
			if( m_paint_colors.m_Size <= 0 )
				continue;

			power = most_painted( );
			return true;
		}

		power = sdk::no_gel;
		return true;
	}

	bool EngineBridge::sweep( const vector_t& from, const vector_t& to, const vector_t& mins, const vector_t& maxs,
	                          const std::int32_t* only, std::size_t count, std::int32_t skip,
	                          sweep_t& out ) const noexcept {
		sdk::IEngineTrace* trace = m_interfaces.engine_trace( );
		if( !server_here( ) || !trace )
			return false;

		SweepFilter filter{ only, count, skip };
		out = trace_box( *trace, sweep_ray( from, to, mins, maxs ), filter );

		return true;
	}

	bool EngineBridge::sweep_past( const vector_t& from, const vector_t& to, const vector_t& mins,
	                               const vector_t& maxs, const std::int32_t* past, std::size_t count,
	                               sweep_t& out ) const noexcept {
		sdk::IEngineTrace* trace = m_interfaces.engine_trace( );
		if( !server_here( ) || !trace )
			return false;

		SweepPastFilter filter{ past, count };
		out = trace_box( *trace, sweep_ray( from, to, mins, maxs ), filter );

		return true;
	}

	bool EngineBridge::players_collide( ) const noexcept {
		return !m_player_avoidance || m_player_avoidance->GetInt( ) == 0;
	}

	std::int32_t EngineBridge::weapon_of( sdk::CBasePlayer* player ) const noexcept {
		if( !sdk::CBasePlayer::fields( ).m_hActiveWeapon.known( ) )
			return -1;

		const std::int32_t weapon = handle_index( player->m_hActiveWeapon( ) );
		const bool         exists = m_server_globals && sdk::edict_entity( *m_server_globals, weapon );

		return exists ? weapon : -1;
	}

	// a player's weapon, or what a portal or a portal gun has of its pair.
	void EngineBridge::portal_fields( sdk::CBaseEntity* entity, server_entity_t& found ) const noexcept {
		for( std::int32_t number = 0; number < 2; ++number ) {
			if( player_entity( number ) == entity ) {
				found.m_weapon = weapon_of( static_cast< sdk::CBasePlayer* >( entity ) );
				return;
			}
		}

		if( std::strcmp( found.m_class, "prop_portal" ) == 0 )
			read_portal( *static_cast< sdk::CProp_Portal* >( entity ), found );
		else if( std::strcmp( found.m_class, "weapon_portalgun" ) == 0 )
			read_portal_gun( *static_cast< sdk::CWeaponPortalgun* >( entity ), found );
	}

	bool EngineBridge::move_entity( std::int32_t index, const vector_t* position, const vector_t* angles,
	                                const vector_t* velocity ) {
		const sdk::CGlobalVars* globals = readable_server( );
		if( !globals )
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

			// the first entity shows where the fields are.
			const auto& known = sdk::CBaseEntity::fields( );
			if( !known.names_known( ) || !known.place_known( ) || !known.box_known( ) ) {
				reason = fields_unknown;
				return false;
			}

			const sdk::datamap_t* map = entity->GetDataDescMap( );

			if( !outputs )
				outputs = output_operations( map );

			read_map_entity( entity, map, outputs, entities );
		}

		return true;
	}

	bool EngineBridge::set_player_damage( std::int32_t player, std::uint8_t mode ) {
		sdk::CBasePlayer* entity = server_here( ) ? player_entity( player ) : nullptr;
		if( !entity || !sdk::CBaseEntity::fields( ).m_takedamage.known( ) )
			return false;

		entity->m_takedamage( ) = mode;

		// only co-op plays a death at a hit that kills nobody.
		const bool robot = m_server_globals->maxClients > 1;
		UnhurtRobots::set( player, robot && mode == sdk::DAMAGE_NO ? entity : nullptr );
		return true;
	}

	bool EngineBridge::set_player_jumped( std::int32_t player ) {
		sdk::CBasePlayer* entity = server_here( ) ? player_entity( player ) : nullptr;
		if( !entity || !sdk::CBasePlayer::fields( ).m_InAirState.known( ) )
			return false;

		entity->m_InAirState( ) = sdk::air_jumped;
		return true;
	}

	bool EngineBridge::end_player_crouch( std::int32_t player ) {
		sdk::CBasePlayer* entity = server_here( ) ? player_entity( player ) : nullptr;
		const bool        known  = sdk::CBasePlayer::fields( ).crouch_known( ) && sdk::CBaseEntity::fields( ).m_fFlags.known( );
		if( !entity || !known )
			return false;

		// the game itself keeps the crouch until there is room below for the legs.
		entity->m_bDucked( )        = false;
		entity->m_bDucking( )       = false;
		entity->m_nDuckTimeMsecs( ) = 0;
		entity->m_fFlags( ) &= ~sdk::FL_DUCKING;
		return true;
	}

	bool EngineBridge::set_player_crouch_time( std::int32_t player, std::int32_t left ) {
		sdk::CBasePlayer* entity = server_here( ) ? player_entity( player ) : nullptr;
		if( !entity || !sdk::CBasePlayer::fields( ).crouch_known( ) )
			return false;

		entity->m_nDuckTimeMsecs( ) = left;
		return true;
	}

	bool EngineBridge::give_chapter_setup( bool betsrighter, bool fly, const char*& why ) {
		sdk::CBasePlayer* player = m_server_active ? player_entity( 0 ) : nullptr;
		if( !player ) {
			why = "no player on this game's server";
			return false;
		}

		const bool no_gravity = fly && !sdk::CBaseEntity::fields( ).m_flGravity.known( );
		if( no_gravity || ( betsrighter && !set_player_damage( 0, 0 ) ) ) {
			why = "the player's m_takedamage or m_flGravity wasn't found";
			return false;
		}

		if( fly )
			player->m_flGravity( ) = ( std::numeric_limits< float >::min )( );

		return true;
	}
}

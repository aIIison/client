#include "gameplay_watch.h"

#include "coop_logic.h"
#include "server/edict.h"

#include <algorithm>
#include <cstring>
#include <iterator>
#include <utility>

namespace p2sr {
	namespace {
		// what these entities are given is a line for a console.
		constexpr const char* command_classes[]{ "point_clientcommand", "point_servercommand",
		                                         "point_broadcastclientcommand" };

		bool takes_commands( const char* class_name ) noexcept {
			return std::any_of( std::begin( command_classes ), std::end( command_classes ),
			                    [ class_name ]( const char* name ) { return std::strcmp( name, class_name ) == 0; } );
		}

		bool prop_portal( const sdk::CBaseEntity& entity ) noexcept {
			const char* const name = sdk::CBaseEntity::fields( ).names_known( ) ? entity.m_iClassname( ) : nullptr;
			return name && std::strcmp( name, "prop_portal" ) == 0;
		}

		bool same_place( const vector_t& one, const vector_t& other ) noexcept {
			return one.m_x == other.m_x && one.m_y == other.m_y && one.m_z == other.m_z;
		}

		const char* text_of( const char* text ) noexcept {
			return text ? text : "";
		}

		// the players are the entities in edicts 1 and 2.
		actor_t activator_of( const sdk::CGlobalVars& globals, const sdk::CBaseEntity* activator ) noexcept {
			if( !activator )
				return actor_t::nobody;

			if( !globals.pEdicts )
				return actor_t::unknown;

			if( activator == sdk::edict_entity( globals, 0 ) )
				return actor_t::nobody;

			for( std::int32_t number = 0; number < globals.maxClients; ++number ) {
				if( activator == sdk::edict_entity( globals, number + 1 ) )
					return player_actor( number );
			}

			return actor_t::entity;
		}

		// whose shot it is. none for a portal of the map's own.
		actor_t shooter_of( const sdk::CProp_Portal& portal ) noexcept {
			if( !sdk::CProp_Portal::fields( ).m_hFiredByPlayer.known( ) )
				return actor_t::unknown;

			const std::uint32_t handle = portal.m_hFiredByPlayer( );
			return handle == sdk::INVALID_EHANDLE_INDEX ? actor_t::nobody : player_actor( handle_index( handle ) - 1 );
		}
	}

	actor_t player_actor( std::int32_t number ) noexcept {
		if( number == 0 )
			return actor_t::first;

		return number == 1 ? actor_t::second : actor_t::unknown;
	}

	actor_t guest_finisher( const std::array< bool, 2 >& touched_before ) noexcept {
		// both in one look, or the finish was there already.
		if( touched_before[ 0 ] == touched_before[ 1 ] )
			return actor_t::unknown;

		// one was in, so the other player ended the run.
		return touched_before[ 0 ] ? actor_t::second : actor_t::first;
	}

	// -- a portal --

	bool PortalTracker::look( const look_t& now, std::int32_t tick, seen_portal_t& seen ) noexcept {
		const bool at_start   = std::exchange( m_at_start, false );
		const bool was_active = std::exchange( m_active, now.m_active );
		seen.m_tick           = tick;

		if( !now.m_active ) {
			seen.m_step     = portal_step_t::gone;
			seen.m_position = m_position;
			return was_active;
		}

		const bool changed = !same_place( now.m_position, m_position );
		m_position         = now.m_position;
		seen.m_position    = now.m_position;

		// it goes on from where it was.
		if( was_active && !now.m_shot ) {
			seen.m_step = portal_step_t::moved;
			return moves( changed, tick );
		}

		if( now.m_shot )
			seen.m_step = portal_step_t::placed;
		else
			seen.m_step = at_start ? portal_step_t::there : portal_step_t::opened;

		m_untold    = false;
		m_told_tick = tick;

		return true;
	}

	bool PortalTracker::moves( bool changed, std::int32_t tick ) noexcept {
		m_untold = m_untold || changed;

		// it came to rest, or it was told a while ago.
		if( !m_untold || ( changed && tick - m_told_tick < move_ticks ) )
			return false;

		m_untold    = false;
		m_told_tick = tick;

		return true;
	}

	// -- the level --

	void GameplayWatch::look_again( ) noexcept {
		m_portals    = { };
		m_shot_count = 0;
		m_search     = true;
		m_begins     = true;

		// what the trackers know of a fly going on stays.
		for( flight_t& flight : m_flights )
			flight.m_begins = true;
	}

	void GameplayWatch::input( const sdk::CGlobalVars& globals, const sdk::CBaseEntity& entity, const char* name,
	                           const sdk::variant_t& value, const sdk::CBaseEntity* activator ) {
		if( !m_listener.m_input )
			return;

		seen_input_t input{ };
		input.m_map    = text_of( globals.mapname );
		input.m_tick   = globals.tickcount;
		input.m_target = text_of( entity.m_iName( ) );
		input.m_class  = text_of( entity.m_iClassname( ) );
		input.m_input  = text_of( name );
		input.m_actor  = activator_of( globals, activator );

		// the parameter: a string as it is, however long, anything else as a map writes it.
		char number[ 64 ]{ };

		if( takes_commands( input.m_class ) )
			input.m_kind = parameter_t::left_out;
		else if( value.fieldType == sdk::FIELD_STRING ) {
			input.m_kind      = parameter_t::text;
			input.m_parameter = text_of( value.iszVal );
		}
		else if( value.fieldType != sdk::FIELD_VOID ) {
			format_variant( value, number, sizeof( number ) );
			input.m_kind      = number[ 0 ] ? parameter_t::text : parameter_t::other;
			input.m_parameter = number;
		}

		// it may open a portal the client doesn't follow yet.
		if( prop_portal( entity ) )
			m_search = true;

		m_listener.m_input( m_listener.m_context, input );
	}

	// -- the portals --

	void GameplayWatch::portal_shot( const sdk::CBaseEntity* portal ) noexcept {
		m_search = true;

		if( m_shot_count < m_shots.size( ) )
			m_shots[ m_shot_count++ ] = portal;
	}

	bool GameplayWatch::shot( const sdk::CBaseEntity* portal ) const noexcept {
		const auto end = m_shots.begin( ) + static_cast< std::ptrdiff_t >( m_shot_count );
		return std::find( m_shots.begin( ), end, portal ) != end;
	}

	void GameplayWatch::look_at_portals( const sdk::CGlobalVars& globals ) {
		if( !m_listener.m_portal || !listened( ) )
			return;

		if( m_search || globals.tickcount >= m_next_search )
			find_portals( globals );

		for( portal_t& portal : m_portals ) {
			if( portal.m_entity )
				look_at( globals, portal );
		}

		m_shot_count = 0;
	}

	// a walk over the server's entities, for the portals that aren't followed yet.
	void GameplayWatch::find_portals( const sdk::CGlobalVars& globals ) {
		const bool begins = std::exchange( m_begins, false );
		m_search          = false;
		m_next_search     = globals.tickcount + search_ticks;
		m_portals_problem = nullptr;

		for( std::int32_t index = 0; index < globals.maxEntities; ++index ) {
			sdk::CBaseEntity* const entity = sdk::edict_entity( globals, index );

			if( !entity || !prop_portal( *entity ) )
				continue;

			// the first portal shows where the fields are.
			static_cast< sdk::CProp_Portal* >( entity )->find_fields( );

			if( !sdk::CProp_Portal::fields( ).pair_known( ) || !sdk::CBaseEntity::fields( ).place_known( ) ) {
				m_portals_problem = "the portals' fields weren't found";
				return;
			}

			// a free place, unless it has one.
			portal_t* place{ };
			bool      followed{ };

			for( portal_t& portal : m_portals ) {
				followed = followed || portal.m_entity == entity;
				place    = place || portal.m_entity ? place : &portal;
			}

			if( followed )
				continue;

			if( !place ) {
				m_portals_problem = "there are more portals than the client follows";
				return;
			}

			place->m_entity        = entity;
			place->m_tracker       = PortalTracker{ begins };
			place->m_seen          = { };
			place->m_seen.m_entity = index;
		}
	}

	void GameplayWatch::look_at( const sdk::CGlobalVars& globals, portal_t& portal ) {
		const sdk::CBaseEntity* const entity = sdk::edict_entity( globals, portal.m_seen.m_entity );
		const bool                    exists = entity == portal.m_entity && prop_portal( *entity );
		PortalTracker::look_t         now{ };

		if( exists ) {
			const auto& door = *static_cast< const sdk::CProp_Portal* >( entity );
			now.m_active     = door.m_bActivated( );
			now.m_shot       = shot( entity );
			now.m_position   = door.m_vecAbsOrigin( );

			// a closed one keeps what it was.
			if( now.m_active ) {
				portal.m_seen.m_player = shooter_of( door );
				portal.m_seen.m_orange = door.m_bIsPortal2( );
				portal.m_seen.m_pair   = door.m_iLinkageGroupID( );
			}
		}

		if( portal.m_tracker.look( now, globals.tickcount, portal.m_seen ) )
			m_listener.m_portal( m_listener.m_context, portal.m_seen );

		if( !exists )
			portal = { };
	}

	// -- the players --

	bool GameplayWatch::sample_crouch_fly( std::int32_t number, const sdk::tractor_beam_t* beam, std::int32_t tick ) {
		flight_t&    flight  = m_flights[ static_cast< std::size_t >( number ) ];
		bool         started = false;
		crouch_fly_t state   = crouch_fly_t::unknown;

		if( beam ) {
			started = flight.m_tracker.sample( beam->m_count, beam->m_handle );
			state   = flight.m_tracker.flying( ) ? crouch_fly_t::on : crouch_fly_t::off;
		}
		else
			flight.m_tracker = { };

		if( !m_listener.m_crouch_fly || !listened( ) ) {
			flight.m_begins = true;
			return started;
		}

		if( !flight.m_begins && state == flight.m_told )
			return started;

		// a change is one between two states that the client saw.
		const bool known = state != crouch_fly_t::unknown && flight.m_told != crouch_fly_t::unknown;

		seen_crouch_fly_t seen{ };
		seen.m_tick    = tick;
		seen.m_player  = player_actor( number );
		seen.m_state   = state;
		seen.m_changed = known && !flight.m_begins;

		flight.m_told   = state;
		flight.m_begins = false;
		m_listener.m_crouch_fly( m_listener.m_context, seen );

		return started;
	}

	void GameplayWatch::finished( const cm_finish_t& finish, std::int32_t tick ) {
		if( m_listener.m_finish && listened( ) )
			m_listener.m_finish( m_listener.m_context, finish, tick );
	}
}

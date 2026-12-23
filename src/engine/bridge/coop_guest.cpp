#include "coop_guest.h"

#include "console.h"
#include "interfaces/server.h"

#include <cfloat>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace p2sr {

	namespace {

		// the guest looks for the end node twice a second until it's there.
		constexpr std::uint32_t end_node_search_frames{ 30 };

		// a placement whose portal never shows moving is dropped after this.
		constexpr std::uint32_t portal_wait_frames{ 120 };

		// a portal not on a wall is at the game's invalid vector, every component FLT_MAX (docs/re/crosshair.md).
		bool on_wall( const vector_t& at ) noexcept {
			return at.m_x != FLT_MAX || at.m_y != FLT_MAX || at.m_z != FLT_MAX;
		}
	}

	CoopGuest* CoopGuest::m_instance{ };

	bool client_fields_t::own_player_known( ) const noexcept {
		return m_local_origin.known( ) && m_velocity.known( ) && m_flags.known( );
	}

	bool client_fields_t::gun_known( ) const noexcept {
		const bool portals = m_blue_portal.known( ) && m_orange_portal.known( );
		const bool fires   = m_can_fire_blue.known( ) && m_can_fire_orange.known( );

		return m_portalgun && m_active_weapon.known( ) && portals && fires;
	}

	bool client_fields_t::portals_known( ) const noexcept {
		if( !m_portal || !m_portals_placed.known( ) || !m_portal_origin.known( ) )
			return false;

		return m_portal_secondary.known( ) && m_portal_activated.known( ) && m_portal_fired_by.known( );
	}

	bool client_fields_t::end_node_known( ) const noexcept {
		return m_base_animating && m_skin.known( ) && m_model_index.known( ) && m_team.known( );
	}

	CoopGuest::~CoopGuest( ) {
		disconnect( );

		if( m_instance == this )
			m_instance = nullptr;
	}

	void CoopGuest::connect( const sources_t& sources, problem_fn_t problem, void* context ) {
		m_sources  = sources;
		m_instance = this;

		find_fields( );
		report_missing_fields( problem, context );
		find_events( problem, context );
		wrap_buttons( problem, context );
	}

	void CoopGuest::disconnect( ) noexcept {
		unwrap_buttons( );
		level_loaded( );

		for( bool& fires : m_fires )
			fires = false;

		m_sources = sources_t{ };
	}

	// the networked fields, from the client's own tables.
	void CoopGuest::find_fields( ) {
		client_fields_t&        fields  = m_fields;
		const sdk::ClientClass* classes = m_sources.m_base_client ? m_sources.m_base_client->GetAllClasses( ) : nullptr;
		fields                          = client_fields_t{ };

		// a player: the numbers of the level, where they are and where they look.
		if( const sdk::ClientClass* player = find_client_class( classes, "CPortal_Player" ) ) {
			fields.m_seconds_taken  = recv_prop_offset( player->m_pRecvTable, "m_StatsThisLevel.fNumSecondsTaken" );
			fields.m_portals_placed = recv_prop_offset( player->m_pRecvTable, "m_StatsThisLevel.iNumPortalsPlaced" );
			fields.m_team           = recv_prop_offset( player->m_pRecvTable, "m_iTeamNum" );
			fields.m_local_origin   = recv_prop_offset( player->m_pRecvTable, "portallocaldata.m_vecOrigin" );
			fields.m_other_origin   = recv_prop_offset( player->m_pRecvTable, "portalnonlocaldata.m_vecOrigin" );
			fields.m_velocity       = recv_prop_offset( player->m_pRecvTable, "m_vecVelocity[0]" );
			fields.m_flags          = recv_prop_offset( player->m_pRecvTable, "m_fFlags" );
			fields.m_active_weapon  = recv_prop_offset( player->m_pRecvTable, "m_hActiveWeapon" );
			fields.m_eye_pitch      = recv_prop_offset( player->m_pRecvTable, "m_angEyeAngles[0]" );
			fields.m_eye_yaw        = recv_prop_offset( player->m_pRecvTable, "m_angEyeAngles[1]" );
			fields.m_view_offset    = recv_prop_offset( player->m_pRecvTable, "m_vecViewOffset[0]" );
		}

		// their gun: what it can fire and where its portals are.
		fields.m_portalgun = find_client_class( classes, "CWeaponPortalgun" );
		if( fields.m_portalgun ) {
			fields.m_can_fire_blue   = recv_prop_offset( fields.m_portalgun->m_pRecvTable, "m_bCanFirePortal1" );
			fields.m_can_fire_orange = recv_prop_offset( fields.m_portalgun->m_pRecvTable, "m_bCanFirePortal2" );
			fields.m_blue_portal     = recv_prop_offset( fields.m_portalgun->m_pRecvTable, "m_vecBluePortalPos" );
			fields.m_orange_portal   = recv_prop_offset( fields.m_portalgun->m_pRecvTable, "m_vecOrangePortalPos" );
		}

		// a prop's looks.
		fields.m_base_animating = find_client_class( classes, "CBaseAnimating" );
		if( fields.m_base_animating ) {
			fields.m_skin        = recv_prop_offset( fields.m_base_animating->m_pRecvTable, "m_nSkin" );
			fields.m_model_index = recv_prop_offset( fields.m_base_animating->m_pRecvTable, "m_nModelIndex" );
		}

		// a portal itself.
		fields.m_portal = find_client_class( classes, "CProp_Portal" );
		if( fields.m_portal ) {
			fields.m_portal_origin    = recv_prop_offset( fields.m_portal->m_pRecvTable, "m_ptOrigin" );
			fields.m_portal_secondary = recv_prop_offset( fields.m_portal->m_pRecvTable, "m_bIsPortal2" );
			fields.m_portal_activated = recv_prop_offset( fields.m_portal->m_pRecvTable, "m_bActivated" );
			fields.m_portal_fired_by  = recv_prop_offset( fields.m_portal->m_pRecvTable, "m_hFiredByPlayer" );
		}
	}

	void CoopGuest::report_missing_fields( problem_fn_t problem, void* context ) const {
		if( !m_fields.gun_known( ) )
			problem(
			    context,
			    "custom_quickhud: the client's portal gun fields weren't found; the custom quickhud shows no portals" );

		if( !m_fields.own_player_known( ) )
			problem( context, "coop guest: the client's player position fields weren't found; the HUD's speed and zone "
			                  "splits stay empty as a guest" );

		if( !m_fields.m_other_origin.known( ) )
			problem( context,
			         "coop guest: the client's partner position field wasn't found; the partner's zone rules are "
			         "off as a guest" );

		if( !m_fields.m_view_offset.known( ) )
			problem( context,
			         "coop guest: the client's view offset field wasn't found; the HUD's position shows no eye as "
			         "a guest or in a demo" );
	}

	// what a guest can fire, and why not.
	void CoopGuest::find_events( problem_fn_t problem, void* context ) {
		const bool entities = m_sources.m_entities && m_sources.m_engine;

		// the challenge mode timer.
		const bool timer = entities && m_fields.m_seconds_taken.known( ) && m_sources.m_challenges;
		set_fires( event_t::cm_timer_start, timer );
		set_fires( event_t::cm_timer_stop, timer && m_sources.m_scoreboard );

		if( !timer )
			problem( context,
			         "coop guest: the client's player statistics weren't found; cm_timer_start and cm_timer_stop "
			         "are off as a guest" );

		// its portals.
		const bool portals = entities && m_fields.portals_known( );
		set_fires( event_t::portal_placed, portals );

		if( !portals )
			problem( context, "coop guest: the client's portal fields weren't found; portal_placed is off as a guest" );

		// the end flags.
		const bool node = entities && m_fields.end_node_known( );
		set_fires( event_t::cm_flags, node && m_sources.m_models );

		if( !node )
			problem( context, "coop guest: the client's end node fields weren't found; cm_flags is off as a guest" );
		else if( !m_sources.m_models )
			problem( context,
			         "coop guest: the model lookup isn't available on this OS yet; cm_flags is off as a guest" );
	}

	// a guest's buttons: every key bound to a button runs "+name <key>" when it goes down and
	// "-name <key>" when it comes up, in the client's own console, so the guest sees its
	// presses without the server's user commands (docs/re/coop.md "A guest's own player").
	void CoopGuest::wrap_buttons( problem_fn_t problem, void* context ) {
		bool all = true;

		for( std::size_t index = 0; index < client_button_count * 2; ++index ) {
			char name[ 32 ];
			std::snprintf( name, sizeof( name ), "%c%s", index % 2 ? '-' : '+', client_buttons[ index / 2 ].m_name );
			all = m_button_wraps[ index ].install( m_sources.m_cvar, name, &ButtonCommand ) && all;
		}

		m_buttons_wrapped = all;

		if( !all ) {
			unwrap_buttons( );
			problem(
			    context,
			    "coop guest: the client's button commands couldn't be wrapped; the HUD's inputs stay dark as a guest" );
		}
	}

	void CoopGuest::unwrap_buttons( ) {
		for( CommandWrap& wrap : m_button_wraps )
			wrap.remove( );

		m_buttons_wrapped = false;
	}

	void P2SR_CDECL CoopGuest::ButtonCommand( const sdk::CCommand& command ) {
		CoopGuest*  guest = m_instance;
		std::size_t index{ };
		bool        down{ };
		if( !guest || command.ArgC( ) < 1 || !parse_button_command( command.Arg( 0 ), index, down ) )
			return;

		// the slot the command runs for: cmd2 runs it for the second splitscreen player.
		if( guest->m_sources.m_engine ) {
			const int   slot = guest->m_sources.m_engine->GetActiveSplitScreenPlayerSlot( );
			const char* key  = command.ArgC( ) > 1 ? command.Arg( 1 ) : nullptr;
			guest->m_buttons.command( slot == 1 ? 1 : 0, index, down, key );
		}

		guest->m_button_wraps[ index * 2 + ( down ? 0 : 1 ) ].call_original( command );
	}

	std::int32_t CoopGuest::read_player( ) const noexcept {
		// online the guest is entity 2 and the host 1; a split-screen slot's player is the slot's entity.
		return m_view_slot >= 0 ? m_view_slot + 1 : m_sources.m_engine->GetLocalPlayer( );
	}

	void CoopGuest::players( player_state_t& player, player_state_t& partner ) {
		player                    = player_state_t{ };
		partner                   = player_state_t{ };
		const std::int32_t number = read_player( );

		// the buttons are the guest's own even before its player is there.
		if( m_buttons_wrapped ) {
			const std::size_t slot = m_view_slot == 1 ? 1 : 0;
			player.m_buttons       = m_buttons.held( slot );
			player.m_buttons_seen  = m_buttons.take_seen( slot );
			player.m_forward_move  = button_move( player.m_buttons, button_forward, button_back );
			player.m_side_move     = button_move( player.m_buttons, button_move_right, button_move_left );
		}

		const void* own = m_fields.own_player_known( ) ? entity( number ) : nullptr;
		if( own ) {
			const std::uint32_t flags = m_fields.m_flags.of( own );
			player.m_position         = m_fields.m_local_origin.of( own );
			player.m_velocity         = m_fields.m_velocity.of( own );
			player.m_grounded         = ( flags & sdk::entity_flag_on_ground ) != 0;
			player.m_ducked           = ( flags & sdk::entity_flag_ducking ) != 0;
			player.m_known            = true;
			m_sources.m_engine->GetViewAngles( &player.m_angles.m_x );
		}

		// the partner: its position only, a snapshot late; its velocity and buttons never reach this client.
		const bool  coop  = m_fields.m_other_origin.known( ) && ( number == 1 || number == 2 );
		const void* other = coop ? entity( 3 - number ) : nullptr;
		if( other ) {
			partner.m_position = m_fields.m_other_origin.of( other );
			partner.m_known    = true;
		}
	}

	bool CoopGuest::view_offset( vector_t& offset ) const noexcept {
		const void* player = m_fields.m_view_offset.known( ) ? entity( read_player( ) ) : nullptr;
		if( !player )
			return false;

		offset = m_fields.m_view_offset.of( player );
		return true;
	}

	bool CoopGuest::sent_angles( vector_t& angles ) const noexcept {
		const bool  known  = m_fields.m_eye_pitch.known( ) && m_fields.m_eye_yaw.known( );
		const void* player = known ? own_player( ) : nullptr;
		if( !player )
			return false;

		// sent as 0 to 360; a view's pitch is -90 to 90.
		angles = { std::remainder( m_fields.m_eye_pitch.of( player ), 360.0f ),
		           std::remainder( m_fields.m_eye_yaw.of( player ), 360.0f ), 0.0f };

		return true;
	}

	void CoopGuest::level_loaded( ) noexcept {
		m_counted         = false;
		m_portals         = 0;
		m_pending_portals = 0;
		m_pending_frames  = 0;

		for( seen_portal_t& portal : m_seen_portals )
			portal = seen_portal_t{ };

		m_end_node_index  = -1;
		m_end_node        = nullptr;
		m_end_node_search = 0;
	}

	bool CoopGuest::portal_gun( std::int32_t player, portal_gun_t& out ) const noexcept {
		if( !m_sources.m_entities || !m_fields.gun_known( ) )
			return false;

		// no gun, unless one is found.
		out                = { };
		const void* holder = entity( player );
		if( !holder )
			return true;

		// no weapon is the invalid handle, whose index is past every entity: the entity list doesn't check it.
		const std::int32_t index  = handle_index( m_fields.m_active_weapon.of( holder ) );
		const bool         exists = index > 0 && index <= m_sources.m_entities->GetHighestEntityIndex( );
		const void*        weapon = exists ? entity_of_class( index, m_fields.m_portalgun ) : nullptr;
		if( !weapon )
			return true;

		out.m_held          = true;
		out.m_can_fire[ 0 ] = m_fields.m_can_fire_blue.of( weapon ) != 0;
		out.m_can_fire[ 1 ] = m_fields.m_can_fire_orange.of( weapon ) != 0;
		out.m_placed[ 0 ]   = on_wall( m_fields.m_blue_portal.of( weapon ) );
		out.m_placed[ 1 ]   = on_wall( m_fields.m_orange_portal.of( weapon ) );

		return true;
	}

	void* CoopGuest::entity( std::int32_t index ) const noexcept {
		return m_sources.m_entities && index > 0 ? m_sources.m_entities->GetClientEntity( index ) : nullptr;
	}

	const void* CoopGuest::entity_of_class( std::int32_t index, const sdk::ClientClass* wanted ) const {
		sdk::IClientNetworkable* networkable = m_sources.m_entities->GetClientNetworkable( index );
		return networkable && networkable->GetClientClass( ) == wanted ? entity( index ) : nullptr;
	}

	const void* CoopGuest::own_player( ) const noexcept {
		return m_sources.m_engine ? entity( m_sources.m_engine->GetLocalPlayer( ) ) : nullptr;
	}

	bool CoopGuest::count_portals( std::int32_t placed ) {
		// a new level, or the statistic was reset.
		if( !m_counted || placed < m_portals ) {
			m_counted         = true;
			m_portals         = placed;
			m_pending_portals = 0;

			return true;
		}

		if( placed > m_portals ) {
			m_pending_portals += placed - m_portals;
			m_portals        = placed;
			m_pending_frames = 0;
		}

		return false;
	}

	bool CoopGuest::portal_moved( std::int32_t index, const vector_t& origin ) {
		// the portal's own entry, else a free one, else one that is taken over.
		seen_portal_t* seen = nullptr;
		for( seen_portal_t& entry : m_seen_portals ) {
			if( entry.m_index == index || ( !seen && entry.m_index < 0 ) )
				seen = &entry;

			if( entry.m_index == index )
				break;
		}

		if( !seen )
			seen = &m_seen_portals[ static_cast< std::size_t >( index ) % 4 ];

		const bool moved = seen->m_index != index || std::memcmp( &seen->m_origin, &origin, sizeof( origin ) ) != 0;
		seen->m_index    = index;
		seen->m_origin   = origin;

		return moved;
	}

	// the portals placed statistic goes up when one of the player's portals moved; which one, and where, comes from the
	// portal entities the player fired. the entity list is walked only on those frames.
	void CoopGuest::report_portals( const void* player, std::int32_t tick ) {
		// at the start, what is there is where the player's portals already were.
		const bool only_note = count_portals( m_fields.m_portals_placed.of( player ) );
		if( !only_note && !m_pending_portals )
			return;

		const int local   = m_sources.m_engine->GetLocalPlayer( );
		const int highest = m_sources.m_entities->GetHighestEntityIndex( );
		for( int index = 1; index <= highest; ++index ) {
			const void* portal = entity_of_class( index, m_fields.m_portal );
			if( !portal || handle_index( m_fields.m_portal_fired_by.of( portal ) ) != local ||
			    !m_fields.m_portal_activated.of( portal ) )
				continue;

			const vector_t origin = m_fields.m_portal_origin.of( portal );
			const bool     moved  = portal_moved( index, origin );
			if( only_note || !moved || m_pending_portals <= 0 )
				continue;

			--m_pending_portals;
			const std::int32_t number = m_fields.m_portal_secondary.of( portal ) ? 1 : 0;
			m_sources.m_events->dispatch( portal_placed_event_t{ 0, number, origin, tick } );
		}

		if( m_pending_portals && ++m_pending_frames > portal_wait_frames )
			m_pending_portals = 0;
	}

	// the end node networks as a plain CBaseAnimating; it is the one with the node's model.
	bool CoopGuest::find_end_node( ) {
		if( m_end_node && entity( m_end_node_index ) == m_end_node )
			return true;

		m_end_node = nullptr;

		// not every frame.
		if( m_end_node_search ) {
			--m_end_node_search;
			return false;
		}

		m_end_node_search = end_node_search_frames;

		const std::int32_t model = end_node_model( );
		if( model < 0 )
			return false;

		const int highest = m_sources.m_entities->GetHighestEntityIndex( );
		for( int index = 1; index <= highest; ++index ) {
			const void* node = entity_of_class( index, m_fields.m_base_animating );
			if( node && m_fields.m_model_index.of( node ) == model ) {
				m_end_node_index = index;
				m_end_node       = node;

				return true;
			}
		}

		return false;
	}

	std::int32_t CoopGuest::end_node_model( ) const noexcept {
		return m_sources.m_models ? m_sources.m_models->GetModelIndex( cm_end_node_model ) : -1;
	}

	void CoopGuest::print_end_node( ) const {
		const bool known = m_end_node && m_fields.m_skin.known( );
		console_print( "[p2sr] coop end node model %d entity %d skin %d\n", end_node_model( ),
		               m_end_node ? m_end_node_index : -1,
		               known ? static_cast< int >( m_fields.m_skin.of( m_end_node ) ) : -1 );
	}

	// the end node's skin says which team's flag is in.
	bool CoopGuest::report_flags( const void* player, std::int32_t tick, player_flags_t& touched ) {
		cm_end_flags_t flags{ };
		if( !find_end_node( ) || !cm_end_flags_from_skin( m_fields.m_skin.of( m_end_node ), flags ) )
			return false;

		const std::int32_t team = m_fields.m_team.of( player );
		if( team != coop_team_first && team != coop_team_second )
			return false;

		// the flags of the guest and of its partner.
		const bool now[ 2 ]{ team == coop_team_first ? flags.m_first : flags.m_second,
		                     team == coop_team_first ? flags.m_second : flags.m_first };
		bool changed{ };

		for( std::int32_t number = 0; number < 2; ++number ) {
			if( now[ number ] == touched[ number ] )
				continue;

			// a flag that isn't touched any more: a savestate of the host's took it back.
			touched[ number ] = now[ number ];
			if( !now[ number ] )
				continue;

			changed = true;
			m_sources.m_events->dispatch( cm_flags_event_t{ number, tick } );
		}

		return changed && touched[ 0 ] && touched[ 1 ];
	}
}

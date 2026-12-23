#include "engine_bridge.h"

#include "console.h"
#include "engine_signatures.h"

#include <cfloat>
#include <cstdio>
#include <cstring>
#include <string_view>

// what the bridge reads from the client's own entities (docs/re/coop.md): a coop
// guest doesn't see the server, so its players, its buttons and its events
// come from what the game sends its client.

namespace p2sr {

	namespace {

		// the guest looks for the end node twice a second until it's there.
		constexpr std::uint32_t end_node_search_frames{ 30 };

		// a placement whose portal never shows moving is dropped after this.
		constexpr std::uint32_t portal_wait_frames{ 120 };

		// a portal not on a wall is at the game's invalid vector, every
		// component FLT_MAX (docs/re/crosshair.md).
		bool on_wall( const vector_t& at ) noexcept {
			return at.m_x != FLT_MAX || at.m_y != FLT_MAX || at.m_z != FLT_MAX;
		}

		const char* vector_text( const vector_t& vector, char ( &out )[ 64 ] ) {
			std::snprintf( out, sizeof( out ), "%.1f %.1f %.1f", static_cast< double >( vector.m_x ),
			               static_cast< double >( vector.m_y ), static_cast< double >( vector.m_z ) );
			return out;
		}
	}

	bool EngineBridge::client_fields_t::own_player_known( ) const noexcept {
		return m_local_origin.known( ) && m_velocity.known( ) && m_flags.known( );
	}

	bool EngineBridge::client_fields_t::gun_known( ) const noexcept {
		const bool portals = m_blue_portal.known( ) && m_orange_portal.known( );
		const bool fires   = m_can_fire_blue.known( ) && m_can_fire_orange.known( );

		return m_portalgun && m_active_weapon.known( ) && portals && fires;
	}

	bool EngineBridge::client_fields_t::portals_known( ) const noexcept {
		if( !m_portal || !m_portals_placed.known( ) || !m_portal_origin.known( ) )
			return false;

		return m_portal_secondary.known( ) && m_portal_activated.known( ) && m_portal_fired_by.known( );
	}

	bool EngineBridge::client_fields_t::end_node_known( ) const noexcept {
		return m_base_animating && m_skin.known( ) && m_model_index.known( ) && m_team.known( );
	}

	// the networked fields, from the client's own tables.
	void EngineBridge::find_client_fields( ) {
		client_fields_t&        fields      = m_client_fields;
		sdk::IBaseClientDLL*    base_client = m_interfaces.base_client( );
		const sdk::ClientClass* classes     = base_client ? base_client->GetAllClasses( ) : nullptr;
		fields                              = client_fields_t{ };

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

		report_missing_fields( );
	}

	void EngineBridge::report_missing_fields( ) {
		const client_fields_t& fields = m_client_fields;
		if( !fields.gun_known( ) )
			add_problem(
			    "custom_quickhud: the client's portal gun fields weren't found; the custom quickhud shows no portals" );

		if( !fields.own_player_known( ) )
			add_problem( "coop guest: the client's player position fields weren't found; the HUD's speed and zone "
			             "splits stay empty as a guest" );

		if( !fields.m_other_origin.known( ) )
			add_problem( "coop guest: the client's partner position field wasn't found; the partner's zone rules are "
			             "off as a guest" );

		if( !fields.m_view_offset.known( ) )
			add_problem( "coop guest: the client's view offset field wasn't found; the HUD's position shows no eye as "
			             "a guest or in a demo" );
	}

	// what a guest can fire, and why not.
	void EngineBridge::find_guest_sources( bool scoreboard ) {
		const client_fields_t& fields   = m_client_fields;
		const bool             entities = m_entity_list && m_engine_client;

		// the challenge mode timer.
		const bool timer = entities && fields.m_seconds_taken.known( ) && m_bonus_challenge;
		set_guest_source( event_t::cm_timer_start, timer );
		set_guest_source( event_t::cm_timer_stop, timer && scoreboard );

		if( !timer )
			add_problem( "coop guest: the client's player statistics weren't found; cm_timer_start and cm_timer_stop "
			             "are off as a guest" );

		// its portals.
		const bool portals = entities && fields.portals_known( );
		set_guest_source( event_t::portal_placed, portals );

		if( !portals )
			add_problem( "coop guest: the client's portal fields weren't found; portal_placed is off as a guest" );

		// the end flags.
		const bool node   = entities && fields.end_node_known( );
		const bool models = m_model_info && m_signatures->model_info_get_model_index_slot;
		set_guest_source( event_t::cm_flags, node && models );

		if( !node )
			add_problem( "coop guest: the client's end node fields weren't found; cm_flags is off as a guest" );
		else if( !models )
			add_problem( "coop guest: the model lookup isn't available on this OS yet; cm_flags is off as a guest" );
	}

	// a guest's buttons: every key bound to a button runs "+name <key>" when it goes down and
	// "-name <key>" when it comes up, in the client's own console, so the guest sees its
	// presses without the server's user commands (docs/re/coop.md "A guest's own player").
	void EngineBridge::install_client_buttons( ) {
		sdk::ICvar* cvar = m_interfaces.cvar( );
		bool        all  = true;

		for( std::size_t index = 0; index < client_button_count * 2; ++index ) {
			char name[ 32 ];
			std::snprintf( name, sizeof( name ), "%c%s", index % 2 ? '-' : '+', client_buttons[ index / 2 ].m_name );
			all = m_button_wraps[ index ].install( cvar, name, &ButtonCommand ) && all;
		}

		m_buttons_wrapped = all;

		if( !all ) {
			remove_client_buttons( );
			add_problem(
			    "coop guest: the client's button commands couldn't be wrapped; the HUD's inputs stay dark as a guest" );
		}
	}

	void EngineBridge::remove_client_buttons( ) {
		for( CommandWrap& wrap : m_button_wraps )
			wrap.remove( );

		m_buttons_wrapped = false;
	}

	void P2SR_CDECL EngineBridge::ButtonCommand( const sdk::CCommand& command ) {
		EngineBridge* bridge = m_instance;
		std::size_t   index{ };
		bool          down{ };
		if( !bridge || command.ArgC( ) < 1 || !parse_button_command( command.Arg( 0 ), index, down ) )
			return;

		// the slot the command runs for: cmd2 runs it for the second
		// splitscreen player.
		const CommandWrap& wrap = bridge->m_button_wraps[ index * 2 + ( down ? 0 : 1 ) ];

		if( !bridge->m_hooks_removed && bridge->m_engine_client ) {
			const int slot = bridge->m_engine_client->GetActiveSplitScreenPlayerSlot( );
			bridge->m_client_buttons.command( slot == 1 ? 1 : 0, index, down,
			                                  command.ArgC( ) > 1 ? command.Arg( 1 ) : nullptr );
		}

		wrap.call_original( command );
	}

	void EngineBridge::client_players( std::int32_t slot, player_state_t& player, player_state_t& partner ) {
		player                       = player_state_t{ };
		partner                      = player_state_t{ };
		const client_fields_t& names = m_client_fields;
		const auto             index = static_cast< std::size_t >( slot == 1 ? 1 : 0 );

		// the buttons are the guest's own even before its player is there.
		player.m_buttons      = m_buttons_wrapped ? m_client_buttons.held( index ) : 0;
		player.m_buttons_seen = m_buttons_wrapped ? m_client_buttons.take_seen( index ) : 0;
		player.m_forward_move = button_move( player.m_buttons, button_forward, button_back );
		player.m_side_move    = button_move( player.m_buttons, button_move_right, button_move_left );

		// online the guest is entity 2 and the host 1; a splitscreen slot's
		// player is the slot's entity.
		const std::int32_t local = m_client_view_slot >= 0 ? static_cast< std::int32_t >( index ) + 1
		                                                   : m_engine_client->GetLocalPlayer( );

		const void* own = names.own_player_known( ) ? client_entity( local ) : nullptr;
		if( own ) {
			const std::uint32_t flags = names.m_flags.of( own );
			player.m_position         = names.m_local_origin.of( own );
			player.m_velocity         = names.m_velocity.of( own );
			player.m_grounded         = ( flags & sdk::entity_flag_on_ground ) != 0;
			player.m_ducked           = ( flags & sdk::entity_flag_ducking ) != 0;
			player.m_known            = true;
			m_engine_client->GetViewAngles( &player.m_angles.m_x );
		}

		// the partner: its position only, a snapshot late; its velocity and
		// buttons never reach this client.
		const bool  has_other = names.m_other_origin.known( ) && ( local == 1 || local == 2 );
		const void* other     = has_other ? client_entity( 3 - local ) : nullptr;
		if( other ) {
			partner.m_position = names.m_other_origin.of( other );
			partner.m_known    = true;
		}
	}

	void P2SR_CDECL EngineBridge::DebugClientPlayerCommand( const sdk::CCommand& command ) {
		EngineBridge* bridge = m_instance;
		if( !bridge )
			return;

		// reading a slot is development; -1 stops in every mode.
		const std::string_view text = command.ArgC( ) == 2 ? command.Arg( 1 ) : "";
		if( text == "-1" ) {
			bridge->m_client_view_slot = -1;
		}
		else if( text == "0" || text == "1" ) {
			if( !bridge->development_allowed( "p2sr_debug_client_player" ) )
				return;

			bridge->m_client_view_slot = text[ 0 ] - '0';
		}
		else if( command.ArgC( ) != 1 ) {
			console_print( "[p2sr] usage: p2sr_debug_client_player [-1|0|1]\n" );
			return;
		}

		bridge->print_client_player( );
	}

	void EngineBridge::print_client_player( ) const {
		const client_fields_t& fields  = m_client_fields;
		const player_state_t&  player  = m_game_state->m_player;
		const player_state_t&  partner = m_game_state->m_partner;
		console_print( "[p2sr] client player: slot %d, fields origin %d other %d velocity %d flags %d, buttons %s; ",
		               m_client_view_slot, fields.m_local_origin.offset( ), fields.m_other_origin.offset( ),
		               fields.m_velocity.offset( ), fields.m_flags.offset( ),
		               m_buttons_wrapped ? "wrapped" : "not wrapped" );

		char place[ 64 ];
		char velocity[ 64 ];
		console_print( "known %d at %s velocity %s grounded %d ducked %d buttons 0x%x seen 0x%x; ",
		               player.m_known ? 1 : 0, vector_text( player.m_position, place ),
		               vector_text( player.m_velocity, velocity ), player.m_grounded ? 1 : 0, player.m_ducked ? 1 : 0,
		               player.m_buttons, player.m_buttons_seen );
		console_print( "partner known %d at %s\n", partner.m_known ? 1 : 0, vector_text( partner.m_position, place ) );

		if( m_server_active ) {
			const player_state_t& server = m_server_players[ m_client_view_slot == 1 ? 1 : 0 ];
			console_print( "[p2sr] server player: known %d at %s velocity %s\n", server.m_known ? 1 : 0,
			               vector_text( server.m_position, place ), vector_text( server.m_velocity, velocity ) );
		}
	}

	void EngineBridge::reset_guest( ) noexcept {
		m_guest_primed          = false;
		m_guest_portals         = 0;
		m_guest_pending_portals = 0;
		m_guest_pending_frames  = 0;

		for( seen_portal_t& portal : m_seen_portals )
			portal = seen_portal_t{ };

		m_end_node_index  = -1;
		m_end_node        = nullptr;
		m_end_node_search = 0;
	}

	bool EngineBridge::portal_gun( std::int32_t slot, portal_gun_t& out ) const noexcept {
		out                           = { };
		const client_fields_t& fields = m_client_fields;
		if( m_hooks_removed || !m_engine_client || !m_entity_list || !fields.gun_known( ) )
			return false;

		if( !m_game_state->m_map[ 0 ] )
			return false;

		const void* player =
		    client_entity( slot_player( m_game_state->m_splitscreen, slot, m_engine_client->GetLocalPlayer( ) ) );
		if( !player )
			return true;

		const std::int32_t weapon_index = handle_index( fields.m_active_weapon.of( player ) );

		// no weapon is the invalid handle, whose index is past every entity: the
		// entity list doesn't check it.
		const bool  exists = weapon_index > 0 && weapon_index <= m_entity_list->GetHighestEntityIndex( );
		const void* weapon = exists ? entity_of_class( weapon_index, fields.m_portalgun ) : nullptr;
		if( !weapon )
			return true;

		out.m_held          = true;
		out.m_can_fire[ 0 ] = fields.m_can_fire_blue.of( weapon ) != 0;
		out.m_can_fire[ 1 ] = fields.m_can_fire_orange.of( weapon ) != 0;
		out.m_placed[ 0 ]   = on_wall( fields.m_blue_portal.of( weapon ) );
		out.m_placed[ 1 ]   = on_wall( fields.m_orange_portal.of( weapon ) );

		return true;
	}

	void* EngineBridge::client_entity( std::int32_t index ) const noexcept {
		return m_entity_list && index > 0 ? m_entity_list->GetClientEntity( index ) : nullptr;
	}

	const void* EngineBridge::entity_of_class( std::int32_t index, const sdk::ClientClass* wanted ) const {
		sdk::IClientNetworkable* networkable = m_entity_list->GetClientNetworkable( index );
		return networkable && networkable->GetClientClass( ) == wanted ? client_entity( index ) : nullptr;
	}

	std::int32_t EngineBridge::end_node_model( ) const noexcept {
		return m_model_info && m_signatures->model_info_get_model_index_slot
		           ? m_model_info->GetModelIndex( cm_end_node_model )
		           : -1;
	}

	// a guest's events from its own client entities. the server sends the
	// local player its statistics (the seconds taken as the exact float the
	// server holds) and every client the end node's skin, a snapshot late.
	void EngineBridge::guest_frame( ) {
		const std::int32_t local  = m_engine_client->GetLocalPlayer( );
		const void*        player = client_entity( local );
		if( !player )
			return;

		const std::int32_t tick = current_tick( );

		if( guest_fires( event_t::cm_timer_start ) ) {
			// the client's tick follows the server tick of the snapshots it
			// gets, so the tick the count began is this one less the count.
			const float seconds = m_client_fields.m_seconds_taken.of( player );
			apply_cm_timer( m_cm_timer.sample( challenge_mode( ), seconds, tick, m_game_state->m_interval_per_tick ) );
		}

		if( guest_fires( event_t::portal_placed ) )
			guest_portals( player, local, tick );

		if( guest_fires( event_t::cm_flags ) )
			guest_flags( player, tick );
	}

	bool EngineBridge::count_guest_portals( std::int32_t placed ) {
		// a new level, or the statistic was reset.
		if( !m_guest_primed || placed < m_guest_portals ) {
			m_guest_primed          = true;
			m_guest_portals         = placed;
			m_guest_pending_portals = 0;

			return true;
		}

		if( placed > m_guest_portals ) {
			m_guest_pending_portals += placed - m_guest_portals;
			m_guest_portals        = placed;
			m_guest_pending_frames = 0;
		}

		return false;
	}

	bool EngineBridge::guest_portal_moved( std::int32_t index, const vector_t& origin ) {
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

	// the portals placed statistic goes up when one of the player's portals
	// moved; which one, and where, comes from the portal entities the
	// player fired. the entity list is walked only on those frames.
	void EngineBridge::guest_portals( const void* player, std::int32_t local, std::int32_t tick ) {
		const client_fields_t& fields = m_client_fields;

		// at the start, what is there is where the player's portals already were.
		const bool only_note = count_guest_portals( fields.m_portals_placed.of( player ) );
		if( !only_note && !m_guest_pending_portals )
			return;

		const int highest = m_entity_list->GetHighestEntityIndex( );
		for( int index = 1; index <= highest; ++index ) {
			const void* portal = entity_of_class( index, fields.m_portal );
			if( !portal || handle_index( fields.m_portal_fired_by.of( portal ) ) != local ||
			    !fields.m_portal_activated.of( portal ) )
				continue;

			const vector_t origin = fields.m_portal_origin.of( portal );
			const bool     moved  = guest_portal_moved( index, origin );
			if( only_note || !moved || m_guest_pending_portals <= 0 )
				continue;

			--m_guest_pending_portals;
			const std::int32_t number = fields.m_portal_secondary.of( portal ) ? 1 : 0;
			m_events->dispatch( portal_placed_event_t{ 0, number, origin, tick } );
		}

		if( m_guest_pending_portals && ++m_guest_pending_frames > portal_wait_frames )
			m_guest_pending_portals = 0;
	}

	// the end node networks as a plain CBaseAnimating; it is the one with
	// the node's model.
	bool EngineBridge::find_end_node( ) {
		if( m_end_node && client_entity( m_end_node_index ) == m_end_node )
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

		const int highest = m_entity_list->GetHighestEntityIndex( );
		for( int index = 1; index <= highest; ++index ) {
			const void* entity = entity_of_class( index, m_client_fields.m_base_animating );
			if( entity && m_client_fields.m_model_index.of( entity ) == model ) {
				m_end_node_index = index;
				m_end_node       = entity;

				return true;
			}
		}

		return false;
	}

	// the end node's skin says which team's flag is in.
	void EngineBridge::guest_flags( const void* player, std::int32_t tick ) {
		if( !find_end_node( ) )
			return;

		cm_end_flags_t flags{ };
		if( !cm_end_flags_from_skin( m_client_fields.m_skin.of( m_end_node ), flags ) )
			return;

		const std::int32_t team = m_client_fields.m_team.of( player );
		if( team != coop_team_first && team != coop_team_second )
			return;

		// the flags of the guest and of its partner.
		const bool touched[ 2 ]{ team == coop_team_first ? flags.m_first : flags.m_second,
		                         team == coop_team_first ? flags.m_second : flags.m_first };
		bool changed{ };

		for( std::int32_t number = 0; number < 2; ++number ) {
			if( touched[ number ] == m_flags_touched[ number ] )
				continue;

			// a flag that isn't touched any more: a savestate of the host's took it back.
			m_flags_touched[ number ] = touched[ number ];
			if( !touched[ number ] )
				continue;

			changed = true;
			m_events->dispatch( cm_flags_event_t{ number, tick } );
		}

		// both flags in: the game ended the run, and the statistic stopped
		// with it. ScoreboardTempUpdate may never come.
		const bool ended = changed && m_flags_touched[ 0 ] && m_flags_touched[ 1 ];
		if( ended && challenge_mode( ) && guest_fires( event_t::cm_timer_start ) )
			apply_cm_timer( m_cm_timer.finish( m_client_fields.m_seconds_taken.of( player ), tick,
			                                   m_game_state->m_interval_per_tick ) );
	}
}

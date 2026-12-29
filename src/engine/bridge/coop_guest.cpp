#include "coop_guest.h"

#include "client/entities.h"
#include "console.h"
#include "server/entities.h"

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

		// the guest's place among the server's players, which events name: the host is 0 (robot.h).
		constexpr std::int32_t own_number{ 1 };

		// what the end flags are read from: the end node's looks and the player's team.
		bool end_node_known( ) noexcept {
			const auto& node = sdk::C_BaseAnimating::fields( );
			return node.m_nSkin.known( ) && node.m_nModelIndex.known( ) &&
			       sdk::C_BaseEntity::fields( ).m_iTeamNum.known( );
		}

		// what the portals placed are read from.
		bool portals_known( ) noexcept {
			return sdk::C_Portal_Player::fields( ).iNumPortalsPlaced.known( ) &&
			       sdk::C_Prop_Portal::fields( ).all_known( );
		}

		// what the held portal gun is read from.
		bool gun_known( ) noexcept {
			return sdk::C_Portal_Player::fields( ).m_hActiveWeapon.known( ) &&
			       sdk::C_WeaponPortalgun::fields( ).portals_known( );
		}

		// a portal not on a wall is at the game's invalid vector, every component FLT_MAX (docs/re/crosshair.md).
		bool on_wall( const vector_t& at ) noexcept {
			return at.m_x != FLT_MAX || at.m_y != FLT_MAX || at.m_z != FLT_MAX;
		}
	}

	CoopGuest* CoopGuest::m_instance{ };

	CoopGuest::~CoopGuest( ) {
		disconnect( );

		if( m_instance == this )
			m_instance = nullptr;
	}

	void CoopGuest::connect( const sources_t& sources, problem_fn_t problem, void* context ) {
		m_sources  = sources;
		m_instance = this;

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

	void CoopGuest::report_missing_fields( problem_fn_t problem, void* context ) const {
		const auto& player = sdk::C_Portal_Player::fields( );

		if( !gun_known( ) )
			problem(
			    context,
			    "custom_quickhud: the client's portal gun fields weren't found; the custom quickhud shows no portals" );

		if( !player.movement_known( ) )
			problem( context, "coop guest: the client's player position fields weren't found; the HUD's speed and zone "
			                  "splits stay empty as a guest" );

		if( !player.nonlocal_vecOrigin.known( ) )
			problem( context,
			         "coop guest: the client's partner position field wasn't found; the partner's zone rules are "
			         "off as a guest" );

		if( !player.m_vecViewOffset.known( ) )
			problem( context,
			         "coop guest: the client's view offset field wasn't found; the HUD's position shows no eye as "
			         "a guest or in a demo" );
	}

	// what a guest can fire, and why not.
	void CoopGuest::find_events( problem_fn_t problem, void* context ) {
		const bool entities = m_sources.m_entities && m_sources.m_engine;

		// the challenge mode timer.
		const bool timer = entities && sdk::C_Portal_Player::fields( ).fNumSecondsTaken.known( ) &&
		                   m_sources.m_challenges;
		set_fires( event_t::cm_timer_start, timer );
		set_fires( event_t::cm_timer_stop, timer && m_sources.m_scoreboard );

		if( !timer )
			problem( context,
			         "coop guest: the client's player statistics weren't found; cm_timer_start and cm_timer_stop "
			         "are off as a guest" );

		// its portals.
		const bool portals = entities && portals_known( );
		set_fires( event_t::portal_placed, portals );

		if( !portals )
			problem( context, "coop guest: the client's portal fields weren't found; portal_placed is off as a guest" );

		// the end flags.
		const bool node = entities && end_node_known( );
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
			all = m_button_wraps[ index ].install( m_sources.m_cvar, name, &button_command ) && all;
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

	void CoopGuest::button_command( const sdk::CCommand& command ) {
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
		const auto&        fields = sdk::C_Portal_Player::fields( );
		const std::int32_t number = read_player( );
		player                    = player_state_t{ };
		partner                   = player_state_t{ };

		// the buttons are the guest's own even before its player is there.
		if( m_buttons_wrapped ) {
			const std::size_t slot = m_view_slot == 1 ? 1 : 0;
			player.m_buttons       = m_buttons.held( slot );
			player.m_buttons_seen  = m_buttons.take_seen( slot );
			player.m_forward_move  = button_move( player.m_buttons, sdk::IN_FORWARD, sdk::IN_BACK );
			player.m_side_move     = button_move( player.m_buttons, sdk::IN_MOVERIGHT, sdk::IN_MOVELEFT );
		}

		const sdk::C_Portal_Player* own = fields.movement_known( ) ? player_entity( number ) : nullptr;
		if( own ) {
			const std::uint32_t flags = own->m_fFlags( );
			player.m_position         = own->local_vecOrigin( );
			player.m_velocity         = own->m_vecVelocity( );
			player.m_grounded         = ( flags & sdk::FL_ONGROUND ) != 0;
			player.m_ducked           = ( flags & sdk::FL_DUCKING ) != 0;
			player.m_known            = true;
			m_sources.m_engine->GetViewAngles( &player.m_angles.m_x );
		}

		// the partner: its position only, a snapshot late; its velocity and buttons never reach this client.
		const bool                  coop  = fields.nonlocal_vecOrigin.known( ) && ( number == 1 || number == 2 );
		const sdk::C_Portal_Player* other = coop ? player_entity( 3 - number ) : nullptr;
		if( other ) {
			partner.m_position = other->nonlocal_vecOrigin( );
			partner.m_known    = true;
		}
	}

	bool CoopGuest::view_offset( vector_t& offset ) const noexcept {
		const bool                  known = sdk::C_Portal_Player::fields( ).m_vecViewOffset.known( );
		const sdk::C_Portal_Player* read  = known ? player_entity( read_player( ) ) : nullptr;
		if( !read )
			return false;

		offset = read->m_vecViewOffset( );
		return true;
	}

	bool CoopGuest::sent_angles( vector_t& angles ) const noexcept {
		const bool                  known = sdk::C_Portal_Player::fields( ).eye_angles_known( );
		const sdk::C_Portal_Player* own   = known ? own_player( ) : nullptr;
		if( !own )
			return false;

		// sent as 0 to 360; a view's pitch is -90 to 90.
		angles = { std::remainder( own->eye_pitch( ), 360.0f ), std::remainder( own->eye_yaw( ), 360.0f ), 0.0f };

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

	std::int32_t CoopGuest::held_weapon( std::int32_t number ) const noexcept {
		const sdk::C_Portal_Player* holder = player_entity( number );
		if( !holder || !sdk::C_Portal_Player::fields( ).m_hActiveWeapon.known( ) )
			return -1;

		return handle_index( holder->m_hActiveWeapon( ) );
	}

	bool CoopGuest::portal_gun( std::int32_t number, portal_gun_t& out ) const noexcept {
		if( !m_sources.m_entities || !gun_known( ) )
			return false;

		// no gun, unless one is found.
		out                                  = { };
		const sdk::C_WeaponPortalgun* weapon = portal_gun_at( held_weapon( number ) );
		if( !weapon )
			return true;

		out.m_held          = true;
		out.m_can_fire[ 0 ] = weapon->m_bCanFirePortal1( );
		out.m_can_fire[ 1 ] = weapon->m_bCanFirePortal2( );
		out.m_placed[ 0 ]   = on_wall( weapon->m_vecBluePortalPos( ) );
		out.m_placed[ 1 ]   = on_wall( weapon->m_vecOrangePortalPos( ) );

		return true;
	}

	sdk::C_BaseEntity* CoopGuest::entity( std::int32_t index ) const noexcept {
		return m_sources.m_entities && index > 0 ? m_sources.m_entities->GetClientEntity( index ) : nullptr;
	}

	const sdk::C_Portal_Player* CoopGuest::own_player( ) const noexcept {
		return m_sources.m_engine ? player_entity( m_sources.m_engine->GetLocalPlayer( ) ) : nullptr;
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
	void CoopGuest::report_portals( const sdk::C_Portal_Player* player, std::int32_t tick ) {
		// at the start, what is there is where the player's portals already were.
		const bool only_note = count_portals( player->iNumPortalsPlaced( ) );
		if( !only_note && !m_pending_portals )
			return;

		const int local   = m_sources.m_engine->GetLocalPlayer( );
		const int highest = m_sources.m_entities->GetHighestEntityIndex( );
		for( int index = 1; index <= highest; ++index ) {
			const auto* portal = entity_of_class< sdk::C_Prop_Portal >( index );
			if( !portal || handle_index( portal->m_hFiredByPlayer( ) ) != local || !portal->m_bActivated( ) )
				continue;

			const vector_t origin = portal->m_ptOrigin( );
			const bool     moved  = portal_moved( index, origin );
			if( only_note || !moved || m_pending_portals <= 0 )
				continue;

			--m_pending_portals;
			const std::int32_t number = portal->m_bIsPortal2( ) ? 1 : 0;
			m_sources.m_events->dispatch( portal_placed_event_t{ own_number, number, origin, tick } );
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
			const auto* node = entity_of_class< sdk::C_BaseAnimating >( index );
			if( node && node->m_nModelIndex( ) == model ) {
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
		const bool known = m_end_node && sdk::C_BaseAnimating::fields( ).m_nSkin.known( );
		console_print( "[p2sr] coop end node model %d entity %d skin %d\n", end_node_model( ),
		               m_end_node ? m_end_node_index : -1, known ? static_cast< int >( m_end_node->m_nSkin( ) ) : -1 );
	}

	// the end node's skin says which team's flag is in.
	bool CoopGuest::report_flags( const sdk::C_Portal_Player* player, std::int32_t tick, player_flags_t& touched ) {
		cm_end_flags_t flags{ };
		if( !find_end_node( ) || !cm_end_flags_from_skin( m_end_node->m_nSkin( ), flags ) )
			return false;

		const std::int32_t team = player->m_iTeamNum( );
		if( team != sdk::coop_team_first && team != sdk::coop_team_second )
			return false;

		// the flags of each player, in the server's order.
		const bool own_first = team == sdk::coop_team_first;
		bool       now[ 2 ]{ };
		now[ own_number ]     = own_first ? flags.m_first : flags.m_second;
		now[ 1 - own_number ] = own_first ? flags.m_second : flags.m_first;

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

#include "engine_bridge.h"

#include "console.h"
#include "engine_signatures.h"
#include "map_entities.h"
#include "text.h"
#include "ticks.h"
#include "vmt.h"

#include <cfloat>
#include <cstdio>
#include <cstring>

// the engine bridge in coop (#103, docs/re/coop.md): the events a guest of
// a stock host fires from what the game sends its client, the finish both
// sides read from ScoreboardTempUpdate, and the channel two P2SR players
// find each other through. nothing here sends anything a stock partner
// would see: a userinfo setting it stores and never reads, and commands
// only to a guest whose setting said it runs P2SR.

namespace p2sr {

	namespace {

		// the online guest is the server's second client: edict 2.
		constexpr std::int32_t guest_client{ 2 };

		// the host reads its guest's setting once a second of server ticks.
		constexpr std::uint32_t host_poll_ticks{ 60 };

		// the guest looks for the end node twice a second until it's there.
		constexpr std::uint32_t end_node_search_frames{ 30 };

		// a placement whose portal never shows moving is dropped after this.
		constexpr std::uint32_t portal_wait_frames{ 120 };
	}

	void EngineBridge::install_coop( ) {
		m_coop_epoch    = std::chrono::steady_clock::now( );
		m_engine_server = m_interfaces.engine_server( );
		m_entity_list   = m_interfaces.entity_list( );
		m_model_info    = m_interfaces.model_info( );

		// the guest's half of the channel: commands a remote server may run,
		// silently (FCVAR_SERVER_CAN_EXECUTE).
		const bool hello = m_commands.add( coop_hello_command, "Coop: the P2SR host says it runs P2SR (the host sends it).", &CoopHelloCommand, nullptr,
		                                   cvar_flag_server_can_execute );
		const bool sync  = m_commands.add( coop_sync_command, "Coop: a timer line from the P2SR host (the host sends it).", &CoopSyncCommand, nullptr,
		                                   cvar_flag_server_can_execute );
		// the host's half of the guest's requests (#1040): the server runs a
		// guest's p2sr_coop_ask itself, as it does its own game's commands.
		if( !m_commands.add( coop_ask_command, "Coop: a request from the P2SR guest (the guest sends it).", &CoopAskCommand, nullptr, cvar_flag_game_dll ) )
			add_problem( "coop: the guest's request command couldn't be added; a P2SR guest's bookmarks don't load here" );
		m_commands.add( "p2sr_debug_coop", "Print what the coop code sees: role, partner, the client's own statistics, the end node, the last ScoreboardTempUpdate and the connection.",
		                &DebugCoopCommand );
		m_commands.add( "p2sr_debug_client_player",
		                "Game tests: read the player of splitscreen slot <0|1> the way a coop guest does (client entity and button commands) instead of the server's; -1 turns it off.",
		                &DebugClientPlayerCommand );
		m_commands.add( "p2sr_debug_fade",
		                "Game tests: fade a player's model on this client, p2sr_debug_fade <0|1> <out|in>; p2sr_debug_fade trace <0|1> prints both players' fades and render fields every frame.",
		                &DebugFadeCommand );
		if( !hello || !sync )
			add_problem( "coop: the console couldn't be reached; a P2SR host takes this client for stock" );

		// the setting: setinfo makes it a userinfo ConVar the engine owns, and
		// every change of it goes to the server, so it is set once per game.
		// the link's settings go first, so a host that sees the protocol
		// already has them all.
		char setting[ 16 ];
		std::snprintf( setting, sizeof( setting ), "%d", coop_protocol );
		if( hello ) {
			for( const char* name : coop_link_settings )
				set_user_setting( name, coop_setting_none );
			set_user_setting( coop_setting, setting );
		}

		if( !m_engine_server )
			add_problem( "coop: the engine's server interface wasn't found; as a host, a P2SR guest is taken for stock" );

		// the networked fields a guest reads, from the client's own tables.
		client_fields_t&           fields      = m_client_fields;
		sdk::IBaseClientDLL*       base_client = m_interfaces.base_client( );
		const sdk::client_class_t* classes     = base_client ? base_client->GetAllClasses( ) : nullptr;
		fields                                 = client_fields_t{ };
		if( const sdk::client_class_t* player = find_client_class( classes, "CPortal_Player" ) ) {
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
		fields.m_portalgun = find_client_class( classes, "CWeaponPortalgun" );
		if( fields.m_portalgun ) {
			fields.m_can_fire_blue   = recv_prop_offset( fields.m_portalgun->m_pRecvTable, "m_bCanFirePortal1" );
			fields.m_can_fire_orange = recv_prop_offset( fields.m_portalgun->m_pRecvTable, "m_bCanFirePortal2" );
			fields.m_blue_portal     = recv_prop_offset( fields.m_portalgun->m_pRecvTable, "m_vecBluePortalPos" );
			fields.m_orange_portal   = recv_prop_offset( fields.m_portalgun->m_pRecvTable, "m_vecOrangePortalPos" );
		}
		if( !fields.m_active_weapon.known( ) || !fields.m_portalgun || !fields.m_can_fire_blue.known( ) || !fields.m_can_fire_orange.known( ) ||
		    !fields.m_blue_portal.known( ) || !fields.m_orange_portal.known( ) )
			add_problem( "custom_quickhud: the client's portal gun fields weren't found; the custom quickhud shows no portals" );
		if( !fields.m_local_origin.known( ) || !fields.m_velocity.known( ) || !fields.m_flags.known( ) )
			add_problem( "coop guest: the client's player position fields weren't found; the HUD's speed and zone splits stay empty as a guest" );
		if( !fields.m_other_origin.known( ) )
			add_problem( "coop guest: the client's partner position field wasn't found; the partner's zone rules are off as a guest" );
		if( !fields.m_view_offset.known( ) )
			add_problem( "coop guest: the client's view offset field wasn't found; the HUD's position shows no eye as a guest or in a demo" );
		install_client_buttons( );
		const char* fade_problem{ };
		if( !m_player_fade.install( classes, fade_problem ) )
			add_problem( fade_problem );
		fields.m_base_animating = find_client_class( classes, "CBaseAnimating" );
		if( fields.m_base_animating ) {
			fields.m_skin        = recv_prop_offset( fields.m_base_animating->m_pRecvTable, "m_nSkin" );
			fields.m_model_index = recv_prop_offset( fields.m_base_animating->m_pRecvTable, "m_nModelIndex" );
		}
		fields.m_portal = find_client_class( classes, "CProp_Portal" );
		if( fields.m_portal ) {
			fields.m_portal_origin    = recv_prop_offset( fields.m_portal->m_pRecvTable, "m_vecOrigin" );
			fields.m_portal_secondary = recv_prop_offset( fields.m_portal->m_pRecvTable, "m_bIsPortal2" );
			fields.m_portal_activated = recv_prop_offset( fields.m_portal->m_pRecvTable, "m_bActivated" );
			fields.m_portal_fired_by  = recv_prop_offset( fields.m_portal->m_pRecvTable, "m_hFiredByPlayer" );
		}

		// every user message reaches the client here; ScoreboardTempUpdate
		// is the official coop result, on the host and on a guest.
		bool scoreboard{ };
		if( base_client && m_signatures->scoreboard_message_type >= 0 ) {
			void** slot = base_client->DispatchUserMessageSlot( );
			m_original_dispatch_user_message.store( reinterpret_cast< dispatch_user_message_fn_t >( *slot ), std::memory_order_release );
			scoreboard = m_dispatch_user_message.install( slot, reinterpret_cast< void* >( &DispatchUserMessage ) );
		}
		if( !scoreboard )
			add_problem( "coop: the client's user messages couldn't be hooked; a coop run never stops finished" );

		// what a guest can fire, and why not.
		const bool entities                                                     = m_entity_list && m_engine_client;
		const bool timer                                                        = entities && fields.m_seconds_taken.known( ) && m_bonus_challenge;
		m_guest_source[ static_cast< std::size_t >( event_t::cm_timer_start ) ] = timer;
		m_guest_source[ static_cast< std::size_t >( event_t::cm_timer_stop ) ]  = timer && scoreboard;
		if( !timer )
			add_problem( "coop guest: the client's player statistics weren't found; cm_timer_start and cm_timer_stop are off as a guest" );

		m_guest_source[ static_cast< std::size_t >( event_t::portal_placed ) ] = entities && fields.m_portals_placed.known( ) && fields.m_portal && fields.m_portal_origin.known( ) &&
		                                                                         fields.m_portal_secondary.known( ) && fields.m_portal_activated.known( ) && fields.m_portal_fired_by.known( );
		if( !m_guest_source[ static_cast< std::size_t >( event_t::portal_placed ) ] )
			add_problem( "coop guest: the client's portal fields weren't found; portal_placed is off as a guest" );

		const bool node_fields                                            = entities && fields.m_base_animating && fields.m_skin.known( ) && fields.m_model_index.known( ) && fields.m_team.known( );
		m_guest_source[ static_cast< std::size_t >( event_t::cm_flags ) ] = node_fields && m_model_info && m_signatures->model_info_get_model_index_slot;
		if( !node_fields )
			add_problem( "coop guest: the client's end node fields weren't found; cm_flags is off as a guest" );
		else if( !m_model_info || !m_signatures->model_info_get_model_index_slot )
			add_problem( "coop guest: the model lookup isn't available on this OS yet; cm_flags is off as a guest" );

		install_coop_level_timing( );
	}

	// coop level timing (#395, docs/re/coop.md "Coop level timing"): the
	// transition commands go through CommandWrap, the variable through the
	// console's global change callback. all three are client.dll's, and a
	// guest runs them as the host does, so both events need no server.
	void EngineBridge::install_coop_level_timing( ) {
		sdk::ICvar* cvar     = m_interfaces.cvar( );
		const bool  video    = m_transition_video.install( cvar, coop_transition_video_command, &TransitionVideoCommand );
		const bool  fadeout  = m_transition_fadeout.install( cvar, coop_transition_fadeout_command, &TransitionFadeoutCommand );
		m_primary_fullscreen = cvar ? static_cast< const con_var_t* >( cvar->FindVar( coop_primary_fullscreen_variable ) ) : nullptr;
		if( fadeout && m_primary_fullscreen ) {
			cvar->InstallGlobalChangeCallback( &ConVarChanged );
			m_change_callback = true;
		} else {
			m_transition_fadeout.remove( );
		}

		m_hooked[ static_cast< std::size_t >( event_t::coop_level_transition ) ] = video;
		m_hooked[ static_cast< std::size_t >( event_t::coop_level_resume ) ]     = m_change_callback;
		if( !video )
			add_problem( "coop: the game's playvideo_end_level_transition wasn't found; coop_level_transition is off and the coop loading videos play" );
		if( !m_change_callback )
			add_problem( "coop: the game's stop_transition_videos_fadeout or ss_force_primary_fullscreen wasn't found; coop_level_resume is off" );
		if( !m_intro_video.install( cvar, coop_intro_video_command, &IntroVideoCommand ) )
			add_problem( "coop: the game's playvideo_exitcommand_nointerrupt wasn't found; the AMC intro plays" );
	}

	// a guest's buttons (#428): every key bound to a button runs "+name
	// <key>" when it goes down and "-name <key>" when it comes up, in the
	// client's own console, so the guest sees its presses without the
	// server's user commands (docs/re/coop.md "A guest's own player").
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
			add_problem( "coop guest: the client's button commands couldn't be wrapped; the HUD's inputs stay dark as a guest" );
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
			bridge->m_client_buttons.command( slot == 1 ? 1 : 0, index, down, command.ArgC( ) > 1 ? command.Arg( 1 ) : nullptr );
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
		const std::int32_t local = m_client_view_slot >= 0 ? static_cast< std::int32_t >( index ) + 1 : m_engine_client->GetLocalPlayer( );
		const void*        own   = names.m_local_origin.known( ) && names.m_velocity.known( ) && names.m_flags.known( ) ? client_entity( local ) : nullptr;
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
		const void* other = names.m_other_origin.known( ) && ( local == 1 || local == 2 ) ? client_entity( 3 - local ) : nullptr;
		if( other ) {
			partner.m_position = names.m_other_origin.of( other );
			partner.m_known    = true;
		}
	}

	void P2SR_CDECL EngineBridge::DebugClientPlayerCommand( const sdk::CCommand& command ) {
		EngineBridge* bridge = m_instance;
		if( !bridge )
			return;

		// reading a slot is development (#978); -1 stops in every mode.
		const char* text = command.ArgC( ) == 2 ? command.Arg( 1 ) : "";
		if( std::strcmp( text, "-1" ) == 0 )
			bridge->m_client_view_slot = -1;
		else if( std::strcmp( text, "0" ) == 0 || std::strcmp( text, "1" ) == 0 ) {
			if( !bridge->development_allowed( "p2sr_debug_client_player" ) )
				return;
			bridge->m_client_view_slot = text[ 0 ] - '0';
		} else if( command.ArgC( ) != 1 ) {
			console_print( "[p2sr] usage: p2sr_debug_client_player [-1|0|1]\n" );
			return;
		}

		const player_state_t& player = bridge->m_game_state->m_player;
		console_print( "[p2sr] client player: slot %d, fields origin %d other %d velocity %d flags %d, buttons %s; known %d at %.1f %.1f %.1f velocity %.1f %.1f %.1f "
		               "grounded %d ducked %d buttons 0x%x seen 0x%x; partner known %d at %.1f %.1f %.1f\n",
		               bridge->m_client_view_slot, bridge->m_client_fields.m_local_origin.offset( ), bridge->m_client_fields.m_other_origin.offset( ), bridge->m_client_fields.m_velocity.offset( ),
		               bridge->m_client_fields.m_flags.offset( ), bridge->m_buttons_wrapped ? "wrapped" : "not wrapped", player.m_known ? 1 : 0, static_cast< double >( player.m_position.m_x ),
		               static_cast< double >( player.m_position.m_y ), static_cast< double >( player.m_position.m_z ), static_cast< double >( player.m_velocity.m_x ),
		               static_cast< double >( player.m_velocity.m_y ), static_cast< double >( player.m_velocity.m_z ), player.m_grounded ? 1 : 0, player.m_ducked ? 1 : 0,
		               player.m_buttons, player.m_buttons_seen, bridge->m_game_state->m_partner.m_known ? 1 : 0, static_cast< double >( bridge->m_game_state->m_partner.m_position.m_x ),
		               static_cast< double >( bridge->m_game_state->m_partner.m_position.m_y ), static_cast< double >( bridge->m_game_state->m_partner.m_position.m_z ) );
		if( bridge->m_server_active ) {
			const player_state_t& server = bridge->m_server_players[ bridge->m_client_view_slot == 1 ? 1 : 0 ];
			console_print( "[p2sr] server player: known %d at %.1f %.1f %.1f velocity %.1f %.1f %.1f\n", server.m_known ? 1 : 0, static_cast< double >( server.m_position.m_x ),
			               static_cast< double >( server.m_position.m_y ), static_cast< double >( server.m_position.m_z ), static_cast< double >( server.m_velocity.m_x ),
			               static_cast< double >( server.m_velocity.m_y ), static_cast< double >( server.m_velocity.m_z ) );
		}
	}

	void P2SR_CDECL EngineBridge::DebugFadeCommand( const sdk::CCommand& command ) {
		EngineBridge* bridge = m_instance;
		if( !bridge )
			return;

		const char* first  = command.ArgC( ) == 3 ? command.Arg( 1 ) : "";
		const char* second = command.ArgC( ) == 3 ? command.Arg( 2 ) : "";
		if( std::strcmp( first, "trace" ) == 0 && ( std::strcmp( second, "0" ) == 0 || std::strcmp( second, "1" ) == 0 ) ) {
			bridge->m_fade_trace = second[ 0 ] == '1';
			return;
		}
		const bool player = std::strcmp( first, "0" ) == 0 || std::strcmp( first, "1" ) == 0;
		const bool out    = std::strcmp( second, "out" ) == 0;
		if( !player || ( !out && std::strcmp( second, "in" ) != 0 ) ) {
			console_print( "[p2sr] usage: p2sr_debug_fade <0|1> <out|in>, or p2sr_debug_fade trace <0|1>\n" );
			return;
		}
		if( !bridge->development_allowed( "p2sr_debug_fade" ) )
			return;

		if( !bridge->set_player_fade( first[ 0 ] - '0', !out ) )
			console_print( "[p2sr] p2sr_debug_fade: the client's render fields weren't found\n" );
		bridge->print_fade( first[ 0 ] - '0' );
	}

	// one line for the fade test (tests/game/coop_campaign_fade.ps1): the
	// fade, the alpha set on the model's alpha property, the render fields
	// the client received for the player, the server's own, and the weapon
	// faded with it (its index, received fields and whether a clone draws it).
	void EngineBridge::print_fade( std::int32_t player ) noexcept {
		const player_drawn_t drawn = player_drawn( player );
		received_render_t    received{ };
		const bool           client = m_player_fade.received( drawn.m_model, received );
		const std::int32_t   weapon = drawn.m_weapon_index;
		received_render_t    held{ };
		const bool           holds = m_player_fade.received( drawn.m_weapon, held );
		std::int32_t         server_alpha{ -1 };
		std::int32_t         server_mode{ -1 };
		std::int32_t         server_fx{ -1 };
		if( sdk::CBasePlayer* entity = m_server_active ? player_entity( player ) : nullptr ) {
			const sdk::datamap_t* map    = entity->GetDataDescMap( );
			const std::ptrdiff_t  colour = field_offset( map, "m_clrRender", sdk::field_type_t::color32_type );
			const std::ptrdiff_t  mode   = field_offset( map, "m_nRenderMode", sdk::field_type_t::character_type );
			const std::ptrdiff_t  fx     = field_offset( map, "m_nRenderFX", sdk::field_type_t::character_type );
			if( colour > 0 )
				server_alpha = sdk::entity_field_t< std::uint8_t >{ colour + 3 }.of( entity );
			if( mode > 0 )
				server_mode = sdk::entity_field_t< std::uint8_t >{ mode }.of( entity );
			if( fx > 0 )
				server_fx = sdk::entity_field_t< std::uint8_t >{ fx }.of( entity );
		}

		console_print( "[p2sr] fade player %d: shown %.3f set %d; received alpha %d mode %d fx %d; server alpha %d mode %d fx %d; demo %d tick %d; "
		               "weapon %d faded %d alpha %d mode %d fx %d clone %d\n",
		               player, static_cast< double >( player_fade( player ) ), m_player_fade.applied( player ), client ? received.m_alpha : -1, client ? received.m_mode : -1,
		               client ? received.m_fx : -1, server_alpha, server_mode, server_fx, m_game_state->m_demo_playback ? 1 : 0, current_tick( ), weapon,
		               m_player_fade.weapon( player ), holds ? held.m_alpha : -1, holds ? held.m_mode : -1, holds ? held.m_fx : -1, drawn.m_clone ? 1 : 0 );
	}

	void EngineBridge::remove_coop_level_timing( ) {
		if( m_change_callback && m_interfaces.cvar( ) )
			m_interfaces.cvar( )->RemoveGlobalChangeCallback( &ConVarChanged );
		m_change_callback = false;
		m_transition_video.remove( );
		m_transition_fadeout.remove( );
		m_intro_video.remove( );
		m_primary_fullscreen = nullptr;
		m_coop_level.level_end( );
	}

	std::int32_t EngineBridge::controlled_slot( ) const noexcept {
		return m_force_user && m_force_user->value_integer( ) == 1 ? 1 : 0;
	}

	// the game takes the second player's name from name2 only when name2
	// changes, never when the player joins (it joins as "split"), and the
	// setting is archived: while renamed it leaves the game's config, so a
	// runner's name is never saved there (docs/re/coop.md).
	bool EngineBridge::name_second_player( const char* name ) {
		constexpr int archive{ 1 << 7 };
		if( m_hooks_removed || !m_second_name ) {
			m_second_named = false;
			return false;
		}

		char command[ 64 ];
		if( !name ) {
			if( !m_second_named )
				return true;
			m_second_named         = false;
			m_second_name->m_flags = m_second_name_flags;
			return second_player_name_command( m_second_name_saved.c_str( ), command, sizeof( command ) ) && run_command( command );
		}
		if( !second_player_name_command( name, command, sizeof( command ) ) )
			return false;

		if( !m_second_named ) {
			m_second_named      = true;
			m_second_name_saved = m_second_name->value_text( );
			m_second_name_flags = m_second_name->m_flags;
			m_second_name->m_flags &= ~archive;
		}
		// already its name; or name2 already holds it (a player that joined
		// since), which only a change makes the game send.
		alignas( 8 ) std::uint8_t info[ player_info_size ]{ };
		const char*               wanted = command + 7;  // name2 "<name>"
		const std::size_t         length = std::strlen( wanted ) - 1;
		const auto*               known  = reinterpret_cast< const char* >( info + player_info_name );
		if( m_engine_client && m_engine_client->GetPlayerInfo( 2, info ) && std::strlen( known ) == length && std::strncmp( known, wanted, length ) == 0 )
			return true;
		const char* value = m_second_name->value_text( );
		if( std::strlen( value ) == length && std::strncmp( value, wanted, length ) == 0 ) {
			char saved[ 64 ];
			if( second_player_name_command( m_second_name_saved.c_str( ), saved, sizeof( saved ) ) )
				run_command( saved );
		}
		return run_command( command );
	}

	robot_t EngineBridge::robot( ) const noexcept {
		if( m_role == coop_role_t::none || m_game_state->m_demo_playback )
			return robot_t::none;

		const bool second = m_game_state->m_splitscreen ? controlled_slot( ) == 1 : m_role == coop_role_t::guest;
		return second ? robot_t::orange : robot_t::blue;
	}

	bool EngineBridge::show_ghost_model( const player_pose_t* pose ) {
		if( !pose || m_hooks_removed || !m_engine_client ) {
			m_player_model.hide( );
			return false;
		}

		const std::int32_t index = slot_player( m_game_state->m_splitscreen, controlled_slot( ), m_engine_client->GetLocalPlayer( ) );
		return m_player_model.show( *pose, client_entity( index ), robot( ) );
	}

	// the rules time coop levels this way only in a coop session out of
	// challenge mode; splitscreen is a coop session too. a demo of one isn't.
	bool EngineBridge::coop_level_timed( ) const noexcept {
		return m_role != coop_role_t::none && !m_game_state->m_demo_playback && !challenge_mode( );
	}

	// playvideo_end_level_transition <video> <time>: the server sends it to
	// every player as the level ends; the transition is the first one. a
	// coop loading video (#823) never starts: the game's callback would only
	// open its panel, which nothing else waits on.
	void P2SR_CDECL EngineBridge::TransitionVideoCommand( const sdk::CCommand& command ) {
		EngineBridge* bridge = m_instance;
		if( !bridge )
			return;

		if( !bridge->m_hooks_removed && bridge->m_coop_level.transition( bridge->coop_level_timed( ) ) )
			bridge->m_events->dispatch( coop_level_transition_event_t{ bridge->m_level.map( ), bridge->current_tick( ) } );
		if( !bridge->m_hooks_removed && command.ArgC( ) > 1 && coop_loading_video( command.Arg( 1 ) ) ) {
			console_detail( "[p2sr] coop: kept the loading video %s off\n", command.Arg( 1 ) );
			return;
		}
		bridge->m_transition_video.call_original( command );
	}

	// stop_transition_videos_fadeout <time>: the server sends it to each
	// player once the level's start fade begins.
	void P2SR_CDECL EngineBridge::TransitionFadeoutCommand( const sdk::CCommand& command ) {
		EngineBridge* bridge = m_instance;
		if( !bridge )
			return;

		if( !bridge->m_hooks_removed )
			bridge->m_coop_level.fadeout( );
		bridge->m_transition_fadeout.call_original( command );
	}

	// playvideo_exitcommand_nointerrupt <video> <exit command>: a
	// logic_playmovie's movie, live or replayed from a demo. the AMC intro
	// (#1474) opens as the game opens it, then the game's stopvideos closes
	// it at once, which runs its exit command as a runner's own does. called
	// directly: the server sent this command, and the engine refuses a
	// queued stopvideos from it (no FCVAR_SERVER_CAN_EXECUTE). stopvideos
	// reads no arguments, so it gets this command's.
	void P2SR_CDECL EngineBridge::IntroVideoCommand( const sdk::CCommand& command ) {
		EngineBridge* bridge = m_instance;
		if( !bridge )
			return;

		bridge->m_intro_video.call_original( command );
		if( bridge->m_hooks_removed || command.ArgC( ) < 2 || !equal_without_case( command.Arg( 1 ), coop_intro_video ) )
			return;
		if( const con_command_t* const stop = code_command( bridge->m_interfaces.cvar( ), "stopvideos" ) ) {
			stop->m_callback( command );
			console_detail( "[p2sr] coop: stopped the intro video %s\n", command.Arg( 1 ) );
		}
	}

	// every ConVar set anywhere reaches this, changed or not: one compare
	// for all but ss_force_primary_fullscreen, which the local player sets
	// to 0 once the transition fade is over.
	void P2SR_CDECL EngineBridge::ConVarChanged( void* variable, const char*, float ) {
		EngineBridge* bridge = m_instance;
		if( !bridge || bridge->m_hooks_removed || !bridge->m_primary_fullscreen || con_var_t::of( variable ) != bridge->m_primary_fullscreen )
			return;

		if( bridge->m_coop_level.fullscreen( bridge->m_primary_fullscreen->value_integer( ), bridge->coop_level_timed( ) ) )
			bridge->m_events->dispatch( coop_level_resume_event_t{ bridge->m_level.map( ), bridge->current_tick( ) } );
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
		if( m_hooks_removed || !m_engine_client || !m_entity_list || !m_game_state->m_map[ 0 ] || !fields.m_portalgun || !fields.m_active_weapon.known( ) ||
		    !fields.m_blue_portal.known( ) || !fields.m_orange_portal.known( ) || !fields.m_can_fire_blue.known( ) || !fields.m_can_fire_orange.known( ) )
			return false;

		const void* player = client_entity( slot_player( m_game_state->m_splitscreen, slot, m_engine_client->GetLocalPlayer( ) ) );
		if( !player )
			return true;
		const std::int32_t weapon_index = handle_index( fields.m_active_weapon.of( player ) );
		// no weapon is the invalid handle, whose index is past every entity
		// (#957: the entity list doesn't check, and a crash followed).
		sdk::IClientNetworkable* networkable =
		    weapon_index > 0 && weapon_index <= m_entity_list->GetHighestEntityIndex( ) ? m_entity_list->GetClientNetworkable( weapon_index ) : nullptr;
		const void* weapon = networkable && networkable->GetClientClass( ) == fields.m_portalgun ? client_entity( weapon_index ) : nullptr;
		if( !weapon )
			return true;

		// a portal not on a wall is at the game's invalid vector, every
		// component FLT_MAX (docs/re/crosshair.md).
		const auto placed = []( const vector_t& at ) {
			return at.m_x != FLT_MAX || at.m_y != FLT_MAX || at.m_z != FLT_MAX;
		};
		out.m_held          = true;
		out.m_can_fire[ 0 ] = fields.m_can_fire_blue.of( weapon ) != 0;
		out.m_can_fire[ 1 ] = fields.m_can_fire_orange.of( weapon ) != 0;
		out.m_placed[ 0 ]   = placed( fields.m_blue_portal.of( weapon ) );
		out.m_placed[ 1 ]   = placed( fields.m_orange_portal.of( weapon ) );
		return true;
	}

	void* EngineBridge::client_entity( std::int32_t index ) const noexcept {
		return m_entity_list && index > 0 ? m_entity_list->GetClientEntity( index ) : nullptr;
	}

	std::int32_t EngineBridge::end_node_model( ) const noexcept {
		return m_model_info && m_signatures->model_info_get_model_index_slot ? m_model_info->GetModelIndex( cm_end_node_model ) : -1;
	}

	float EngineBridge::coop_seconds( ) const noexcept {
		return std::chrono::duration< float >( std::chrono::steady_clock::now( ) - m_coop_epoch ).count( );
	}

	bool EngineBridge::set_player_fade( std::int32_t player, bool shown ) noexcept {
		return !m_hooks_removed && m_player_fade.set( player, shown, coop_seconds( ) );
	}

	float EngineBridge::player_fade( std::int32_t player ) const noexcept {
		return m_player_fade.value( player, coop_seconds( ) );
	}

	// the client entity of player 0 is entity 1, of player 1 entity 2: in
	// split screen, for a coop host and for a guest alike.
	void EngineBridge::fade_frame( ) noexcept {
		const float now = coop_seconds( );
		for( std::int32_t player = 0; player < 2; ++player ) {
			const player_drawn_t drawn = player_drawn( player );
			const std::int32_t   faded = m_player_fade.weapon( player );
			if( faded >= 0 && faded != drawn.m_weapon_index )
				m_player_fade.give_back( weapon_drawn( faded ) );
			m_player_fade.apply( player, drawn, now );
			if( m_fade_trace )
				print_fade( player );
		}
	}

	void EngineBridge::reset_fades( ) noexcept {
		for( std::int32_t player = 0; player < 2; ++player ) {
			if( m_player_fade.applied( player ) < 0 )
				continue;
			m_player_fade.give_back( player_drawn( player ) );
			if( const std::int32_t weapon = m_player_fade.weapon( player ); weapon >= 0 )
				m_player_fade.give_back( weapon_drawn( weapon ) );
		}
		m_player_fade.reset( );
	}

	// the client entity of player 0 is entity 1, of player 1 entity 2; the
	// weapon is the one it holds. no weapon is the invalid handle, whose
	// index is past every entity (#957).
	player_drawn_t EngineBridge::player_drawn( std::int32_t player ) const noexcept {
		void* model = client_entity( player + 1 );
		if( !model || !m_entity_list || !m_client_fields.m_active_weapon.known( ) )
			return player_drawn_t{ model };

		const std::int32_t index = handle_index( m_client_fields.m_active_weapon.of( model ) );
		player_drawn_t     drawn = index > 0 && index <= m_entity_list->GetHighestEntityIndex( ) ? weapon_drawn( index ) : player_drawn_t{ };
		drawn.m_model            = model;
		return drawn;
	}

	// a weapon by its entity index, with the clone that draws it in another
	// player's hands (docs/re/coop_campaign.md).
	player_drawn_t EngineBridge::weapon_drawn( std::int32_t index ) const noexcept {
		player_drawn_t drawn{ };
		drawn.m_weapon = client_entity( index );
		if( !drawn.m_weapon )
			return drawn;

		drawn.m_weapon_index = index;
		if( const std::ptrdiff_t clone = m_signatures->weapon_clone )
			drawn.m_clone = *reinterpret_cast< void* const* >( static_cast< const std::uint8_t* >( drawn.m_weapon ) + clone );
		return drawn;
	}

	void EngineBridge::coop_frame( bool playing ) {
		const float now = coop_seconds( );

		// the host sees its guest's player on the server; a guest only
		// counts the time it plays.
		// a coop demo looks like a guest's game, but nobody plays it.
		const coop_role_t role    = m_game_state->m_demo_playback ? coop_role_t::none : m_role;
		const bool        present = role == coop_role_t::host ? m_server_players[ 1 ].m_known : playing;
		m_coop.frame( role, m_game_state->m_splitscreen, present, now );

		if( role == coop_role_t::guest && playing )
			guest_frame( );
	}

	// the host's half of the channel, once per server tick: read the
	// guest's setting now and then, and say hello once it says P2SR.
	void EngineBridge::coop_game_frame( ) {
		if( m_role != coop_role_t::host || m_game_state->m_splitscreen || !m_engine_server || !m_server_globals )
			return;
		if( m_host_poll ) {
			--m_host_poll;
			return;
		}

		m_host_poll = host_poll_ticks;
		if( !m_coop.host_reads_setting( ) || !player_entity( 1 ) )
			return;

		const char* value = m_engine_server->GetClientConVarValue( guest_client, coop_setting );
		if( !m_coop.host_setting( value ) )
			return;

		char line[ 64 ];
		std::snprintf( line, sizeof( line ), "%s %d", coop_hello_command, coop_protocol );
		m_engine_server->ClientCommand( m_server_globals->pEdicts + guest_client, line );
	}

	bool EngineBridge::send_coop_sync( const char* line ) {
		if( m_hooks_removed || m_role != coop_role_t::host || m_coop.partner( ) != coop_partner_t::p2sr || !coop_line_safe( line ) || !m_engine_server ||
		    !m_server_active || !m_server_globals || !player_entity( 1 ) )
			return false;

		char command[ max_coop_line + 32 ];
		std::snprintf( command, sizeof( command ), "%s %s", coop_sync_command, line );
		m_engine_server->ClientCommand( m_server_globals->pEdicts + guest_client, command );
		return true;
	}

	// setinfo, only when the value changes: each change goes to the server.
	bool EngineBridge::set_user_setting( const char* name, const char* value ) {
		const con_var_t* current = m_commands.find_variable( name );
		if( current && std::strcmp( current->value_text( ), value ) == 0 )
			return true;

		char      command[ max_coop_line + 64 ];
		const int written = std::snprintf( command, sizeof( command ), "setinfo %s \"%s\"", name, value );
		return written > 0 && static_cast< std::size_t >( written ) < sizeof( command ) && run_command( command );
	}

	bool EngineBridge::set_coop_setting( const char* name, const char* value ) {
		if( m_hooks_removed || m_role == coop_role_t::none || m_coop.partner( ) != coop_partner_t::p2sr || !coop_line_safe( name ) || !coop_line_safe( value ) ||
		    std::strchr( name, ' ' ) )
			return false;

		return set_user_setting( name, value );
	}

	const char* EngineBridge::coop_partner_setting( const char* name ) const {
		if( m_hooks_removed || !m_coop.host_reads_settings( ) || !m_engine_server || !m_server_active || !name || !m_commands.find_variable( name ) )
			return "";

		const char* value = m_engine_server->GetClientConVarValue( guest_client, name );
		return value ? value : "";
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
		if( m_guest_source[ static_cast< std::size_t >( event_t::cm_timer_start ) ] ) {
			// the client's tick follows the server tick of the snapshots it
			// gets, so the tick the count began is this one less the count.
			const float seconds = m_client_fields.m_seconds_taken.of( player );
			apply_cm_timer( m_cm_timer.sample( challenge_mode( ), seconds, tick, m_game_state->m_interval_per_tick ) );
		}
		if( m_guest_source[ static_cast< std::size_t >( event_t::portal_placed ) ] )
			guest_portals( player, local, tick );
		if( m_guest_source[ static_cast< std::size_t >( event_t::cm_flags ) ] )
			guest_flags( player, tick );
	}

	// the portals placed statistic goes up when one of the player's portals
	// moved; which one, and where, comes from the portal entities the
	// player fired. the entity list is walked only on those frames.
	void EngineBridge::guest_portals( const void* player, std::int32_t local, std::int32_t tick ) {
		const client_fields_t& fields = m_client_fields;
		const std::int32_t     count  = fields.m_portals_placed.of( player );
		bool                   prime{ };
		if( !m_guest_primed || count < m_guest_portals ) {
			// a new level, or the statistic was reset: what is there now is
			// where the player's portals already were.
			m_guest_primed          = true;
			m_guest_portals         = count;
			m_guest_pending_portals = 0;
			prime                   = true;
		} else if( count > m_guest_portals ) {
			m_guest_pending_portals += count - m_guest_portals;
			m_guest_portals        = count;
			m_guest_pending_frames = 0;
		}
		if( !prime && !m_guest_pending_portals )
			return;

		const int highest = m_entity_list->GetHighestEntityIndex( );
		for( int index = 1; index <= highest; ++index ) {
			sdk::IClientNetworkable* networkable = m_entity_list->GetClientNetworkable( index );
			if( !networkable || networkable->GetClientClass( ) != fields.m_portal )
				continue;
			const void* portal = client_entity( index );
			if( !portal || handle_index( fields.m_portal_fired_by.of( portal ) ) != local || !fields.m_portal_activated.of( portal ) )
				continue;

			const vector_t origin = fields.m_portal_origin.of( portal );
			seen_portal_t* seen   = nullptr;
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
			if( !prime && moved && m_guest_pending_portals > 0 ) {
				--m_guest_pending_portals;
				m_events->dispatch( portal_placed_event_t{ 0, fields.m_portal_secondary.of( portal ) ? 1 : 0, origin, tick } );
			}
		}

		if( m_guest_pending_portals && ++m_guest_pending_frames > portal_wait_frames )
			m_guest_pending_portals = 0;
	}

	// the end node networks as a plain CBaseAnimating; it is the one with
	// the node's model. its skin says which team's flag is in.
	void EngineBridge::guest_flags( const void* player, std::int32_t tick ) {
		const client_fields_t& fields = m_client_fields;
		if( m_end_node && client_entity( m_end_node_index ) != m_end_node )
			m_end_node = nullptr;
		if( !m_end_node ) {
			if( m_end_node_search ) {
				--m_end_node_search;
				return;
			}
			m_end_node_search = end_node_search_frames;

			const std::int32_t model = end_node_model( );
			if( model < 0 )
				return;

			const int highest = m_entity_list->GetHighestEntityIndex( );
			for( int index = 1; index <= highest && !m_end_node; ++index ) {
				sdk::IClientNetworkable* networkable = m_entity_list->GetClientNetworkable( index );
				if( !networkable || networkable->GetClientClass( ) != fields.m_base_animating )
					continue;
				const void* entity = client_entity( index );
				if( entity && fields.m_model_index.of( entity ) == model ) {
					m_end_node_index = index;
					m_end_node       = entity;
				}
			}
			if( !m_end_node )
				return;
		}

		cm_end_flags_t     flags{ };
		const std::int32_t team = fields.m_team.of( player );
		if( !cm_end_flags_from_skin( fields.m_skin.of( m_end_node ), flags ) || ( team != coop_team_first && team != coop_team_second ) )
			return;

		const bool touched[ 2 ]{ team == coop_team_first ? flags.m_first : flags.m_second, team == coop_team_first ? flags.m_second : flags.m_first };
		bool       changed{ };
		for( std::int32_t number = 0; number < 2; ++number ) {
			if( !touched[ number ] || m_flags_touched[ number ] )
				continue;
			m_flags_touched[ number ] = true;
			changed                   = true;
			m_events->dispatch( cm_flags_event_t{ number, tick } );
		}

		// both flags in: the game ended the run, and the statistic stopped
		// with it (#843). ScoreboardTempUpdate may never come.
		if( changed && m_flags_touched[ 0 ] && m_flags_touched[ 1 ] && challenge_mode( ) && m_guest_source[ static_cast< std::size_t >( event_t::cm_timer_start ) ] )
			apply_cm_timer( m_cm_timer.finish( m_client_fields.m_seconds_taken.of( player ), tick, m_game_state->m_interval_per_tick ) );
	}

	// the official coop result reaches every player, host and guest, as the
	// level ends: the timer stops finished with the time the game sent. the
	// game sends it only inside a match session that never had cheats on
	// (docs/re/coop.md), so the flags finish the timer first (#843) and
	// this only finishes one still running.
	void EngineBridge::on_scoreboard( std::int32_t portals, std::int32_t centiseconds ) {
		m_scoreboard_portals      = portals;
		m_scoreboard_centiseconds = centiseconds;
		if( m_role == coop_role_t::none || !challenge_mode( ) )
			return;

		const bool source = m_role == coop_role_t::host ? m_hooked[ static_cast< std::size_t >( event_t::cm_timer_stop ) ]
		                                                : m_guest_source[ static_cast< std::size_t >( event_t::cm_timer_stop ) ];
		if( source )
			apply_cm_timer( m_cm_timer.finish_ticks( ticks_from_centiseconds( centiseconds, m_game_state->m_interval_per_tick ), current_tick( ) ) );
	}

	// ScoreboardTempUpdate is two longs, portals then centiseconds, in the
	// bf_read the engine just started on the message's bytes.
	bool P2SR_THISCALL_HOOK EngineBridge::DispatchUserMessage( void* self P2SR_EDX, int type, void* data ) {
		EngineBridge* bridge = m_instance;
		std::int32_t  values[ 2 ]{ -1, -1 };
		if( bridge && !bridge->m_hooks_removed && data && type == bridge->m_signatures->scoreboard_message_type ) {
			const auto* message = static_cast< const sdk::bf_read* >( data );
			if( message->m_pData && message->m_nDataBytes == sizeof( values ) )
				std::memcpy( values, message->m_pData, sizeof( values ) );
		}

		const bool result = m_original_dispatch_user_message.load( std::memory_order_acquire )( self, type, data );
		if( values[ 1 ] >= 0 && m_instance == bridge )
			bridge->on_scoreboard( values[ 0 ], values[ 1 ] );

		return result;
	}

	// p2sr_coop_hello <protocol>: from a P2SR host, silently.
	void P2SR_CDECL EngineBridge::CoopHelloCommand( const sdk::CCommand& command ) {
		EngineBridge* bridge = m_instance;
		std::int32_t  protocol{ };
		if( bridge && command.ArgC( ) == 2 && parse_coop_protocol( command.Arg( 1 ), protocol ) )
			bridge->m_coop.guest_hello( protocol );
	}

	bool EngineBridge::send_coop_ask( const char* line ) {
		if( m_hooks_removed || m_role != coop_role_t::guest || m_coop.partner( ) != coop_partner_t::p2sr || !coop_line_safe( line ) )
			return false;

		// cmd sends the line to the server as it is, whatever this game knows.
		char      command[ max_coop_line + 32 ];
		const int written = std::snprintf( command, sizeof( command ), "cmd %s %s", coop_ask_command, line );
		return written > 0 && static_cast< std::size_t >( written ) < sizeof( command ) && run_command( command );
	}

	// p2sr_coop_ask <arguments>: the P2SR guest's request, run by this host's
	// server; anywhere else it does nothing, silently.
	void P2SR_CDECL EngineBridge::CoopAskCommand( const sdk::CCommand& command ) {
		EngineBridge* bridge = m_instance;
		if( !bridge || bridge->m_role != coop_role_t::host || bridge->m_coop.partner( ) != coop_partner_t::p2sr || !bridge->m_coop_ask_listener )
			return;

		const char*        arguments[ 64 ]{ };
		const std::int32_t count = command.ArgC( ) - 1 < 64 ? command.ArgC( ) - 1 : 64;
		for( std::int32_t index = 0; index < count; ++index )
			arguments[ index ] = command.Arg( index + 1 );
		bridge->m_coop_ask_listener( bridge->m_coop_ask_context, count, arguments );
	}

	// p2sr_coop_sync <arguments>: a P2SR host's line for the guest's listener.
	void P2SR_CDECL EngineBridge::CoopSyncCommand( const sdk::CCommand& command ) {
		EngineBridge* bridge = m_instance;
		if( !bridge || bridge->m_role != coop_role_t::guest || bridge->m_coop.partner( ) != coop_partner_t::p2sr || !bridge->m_coop_sync_listener )
			return;

		const char*        arguments[ 64 ]{ };
		const std::int32_t count = command.ArgC( ) - 1 < 64 ? command.ArgC( ) - 1 : 64;
		for( std::int32_t index = 0; index < count; ++index )
			arguments[ index ] = command.Arg( index + 1 );
		bridge->m_coop_sync_listener( bridge->m_coop_sync_context, count, arguments );
	}

	coop_connection_t EngineBridge::coop_connection( ) const {
		if( m_hooks_removed || m_role == coop_role_t::none || !m_game_state )
			return { };

		// online, a host's link to its guest is the server's channel to that
		// client; everyone else's is the client's own channel to the server.
		const bool            splitscreen = m_game_state->m_splitscreen;
		sdk::INetChannelInfo* channel{ };
		if( m_role == coop_role_t::host && !splitscreen )
			channel = m_engine_server ? m_engine_server->GetPlayerNetInfo( guest_client ) : nullptr;
		else
			channel = m_engine_client ? m_engine_client->GetNetChannelInfo( ) : nullptr;
		return read_coop_connection( m_role, splitscreen, channel );
	}

	void EngineBridge::print_coop_status( print_fn_t print, void* context ) const {
		if( m_role == coop_role_t::none )
			return;

		char line[ 256 ];
		if( m_coop.partner( ) == coop_partner_t::p2sr )
			std::snprintf( line, sizeof( line ), "[p2sr]   coop           %s, partner p2sr (protocol %d)", coop_role_name( m_role ), m_coop.protocol( ) );
		else
			std::snprintf( line, sizeof( line ), "[p2sr]   coop           %s, partner %s", coop_role_name( m_role ), coop_partner_name( m_coop.partner( ) ) );
		print( context, line );
		if( m_role == coop_role_t::guest )
			print( context, "[p2sr]   coop guest     entity_input, player_spawn and crouch_fly need the server, so they are off as a guest" );
	}

}

#include "client/user_messages.h"
#include "engine_bridge.h"

#include "console.h"
#include "server/edict.h"
#include "text.h"
#include "ticks.h"
#include "tier1/bitbuf.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string_view>

// the engine bridge in coop (docs/re/coop.md): the finish both sides read from
// ScoreboardTempUpdate, coop level timing, and the channel two P2SR players find each
// other through, which a stock partner never notices. a guest's own: coop_guest.cpp.

namespace p2sr {

	namespace {

		// the host reads its guest's setting once a second of server ticks.
		constexpr std::uint32_t host_poll_ticks{ 60 };

		// a command's arguments for a link listener, without the command's name.
		struct arguments_t {
			const char*  m_values[ sdk::CCommand::COMMAND_MAX_ARGC ]{ };
			std::int32_t m_count;

			explicit arguments_t( const sdk::CCommand& command )
			    : m_count{ std::min( command.ArgC( ) - 1, int{ sdk::CCommand::COMMAND_MAX_ARGC } ) } {
				for( std::int32_t index = 0; index < m_count; ++index )
					m_values[ index ] = command.Arg( index + 1 );
			}
		};
	}

	bool EngineBridge::add_coop_commands( ) {
		// the guest's half of the channel: commands a remote server may run, silently (FCVAR_SERVER_CAN_EXECUTE).
		const bool hello = m_commands.add( coop_hello_name,
		                                   "Coop: the P2SR host says it runs P2SR (the host sends it).",
		                                   &coop_hello_command, nullptr, sdk::FCVAR_SERVER_CAN_EXECUTE );
		const bool sync  = m_commands.add( coop_sync_name,
		                                   "Coop: a timer line from the P2SR host (the host sends it).",
		                                   &coop_sync_command, nullptr, sdk::FCVAR_SERVER_CAN_EXECUTE );

		// the host's half of the guest's requests: the server runs a
		// guest's p2sr_coop_ask itself, as it does its own game's commands.
		if( !m_commands.add( coop_ask_name, "Coop: a request from the P2SR guest (the guest sends it).",
		                     &coop_ask_command, nullptr, sdk::FCVAR_GAMEDLL ) )
			add_problem(
			    "coop: the guest's request command couldn't be added; a P2SR guest's bookmarks don't load here" );

		m_debug.add_coop( );

		if( !hello || !sync )
			add_problem( "coop: the console couldn't be reached; a P2SR host takes this client for stock" );

		return hello;
	}

	// setinfo makes each a userinfo ConVar the engine owns, and every change of it goes to the server, so they are set
	// once per game. the link's settings go first: a host that sees the protocol already has them all.
	void EngineBridge::announce_coop( ) {
		for( const char* name : coop_link_settings )
			set_user_setting( name, coop_setting_none );

		char protocol[ 16 ];
		std::snprintf( protocol, sizeof( protocol ), "%d", coop_protocol );
		set_user_setting( coop_setting, protocol );
	}

	// every user message reaches the client here; ScoreboardTempUpdate
	// is the official coop result, on the host and on a guest.
	bool EngineBridge::hook_scoreboard( ) {
		sdk::IBaseClientDLL* base_client = m_interfaces.base_client( );
		return base_client && m_DispatchUserMessage.install< &DispatchUserMessage >( &base_client->DispatchUserMessage,
		                                                                             m_modules.m_client );
	}

	void EngineBridge::install_coop( ) {
		m_coop_epoch    = std::chrono::steady_clock::now( );
		m_engine_server = m_interfaces.engine_server( );
		m_model_info    = m_interfaces.model_info( );

		// the channel two P2SR players find each other through.
		if( add_coop_commands( ) )
			announce_coop( );

		if( !m_engine_server )
			add_problem(
			    "coop: the engine's server interface wasn't found; as a host, a P2SR guest is taken for stock" );

		const bool scoreboard = hook_scoreboard( );
		if( !scoreboard )
			add_problem( "coop: the client's user messages couldn't be hooked; a coop run never stops finished" );

		connect_guest( scoreboard );

		sdk::C_BaseCombatWeapon::find_clone( sdk::client( ) );
		sdk::C_BasePlayer::find_wearables( sdk::client( ) );

		FadedModels::sources_t drawing{ };
		drawing.m_client      = sdk::client( );
		drawing.m_render_view = m_interfaces.render_view( );
		drawing.m_materials   = m_interfaces.material_system( );

		const char* fade_problem{ };
		if( !m_player_fade.install( m_guest, drawing, fade_problem ) )
			add_problem( fade_problem );

		install_coop_level_timing( );
	}

	// what a guest reads from its own client.
	void EngineBridge::connect_guest( bool scoreboard ) {
		CoopGuest::sources_t sources{ };
		sources.m_events     = m_events;
		sources.m_cvar       = m_interfaces.cvar( );
		sources.m_engine     = m_engine_client;
		sources.m_entities   = m_interfaces.entity_list( );
		sources.m_models     = m_model_info;
		sources.m_challenges = m_bonus_challenge != nullptr;
		sources.m_scoreboard = scoreboard;

		m_guest.connect(
		    sources,
		    []( void* bridge, const char* text ) { static_cast< EngineBridge* >( bridge )->add_problem( text ); },
		    this );
	}

	// coop level timing (docs/re/coop.md "Coop level timing"): the transition commands go
	// through CommandWrap, the variable through the console's global change callback. all three
	// are client.dll's, and a guest runs them as the host does, so both events need no server.
	void EngineBridge::install_coop_level_timing( ) {
		sdk::ICvar* cvar    = m_interfaces.cvar( );
		const bool  video   = m_transition_video.install( cvar, coop_transition_video_command, &transition_video_command );
		const bool  fadeout = m_transition_fadeout.install( cvar, coop_transition_fadeout_command,
		                                                    &transition_fadeout_command );

		// the resume needs the fadeout and the variable it changes; the video alone is enough for the transition.
		m_primary_fullscreen =
		    cvar ? static_cast< const sdk::ConVar* >( cvar->FindVar( coop_primary_fullscreen_variable ) ) : nullptr;
		if( fadeout && m_primary_fullscreen ) {
			cvar->InstallGlobalChangeCallback( &transition_variable_changed );
			m_change_callback = true;
		}
		else
			m_transition_fadeout.remove( );

		// say which of the two events are on.
		if( video )
			set_hooked( event_t::coop_level_transition );
		else
			add_problem( "coop: the game's playvideo_end_level_transition wasn't found; coop_level_transition is off "
			             "and the coop loading videos play" );

		if( m_change_callback )
			set_hooked( event_t::coop_level_resume );
		else
			add_problem( "coop: the game's stop_transition_videos_fadeout or ss_force_primary_fullscreen wasn't found; "
			             "coop_level_resume is off" );

		if( !m_intro_video.install( cvar, coop_intro_video_command, &intro_video_command ) )
			add_problem( "coop: the game's playvideo_exitcommand_nointerrupt wasn't found; the AMC intro plays" );
	}

	void EngineBridge::remove_coop_level_timing( ) {
		if( m_change_callback && m_interfaces.cvar( ) )
			m_interfaces.cvar( )->RemoveGlobalChangeCallback( &transition_variable_changed );

		m_change_callback = false;
		m_transition_video.remove( );
		m_transition_fadeout.remove( );
		m_intro_video.remove( );
		m_primary_fullscreen = nullptr;
		m_coop_level.level_end( );
	}

	std::int32_t EngineBridge::controlled_slot( ) const noexcept {
		return m_force_user && m_force_user->GetInt( ) == 1 ? 1 : 0;
	}

	void EngineBridge::add_held_name( player_cvars_t& held ) const {
		if( m_second_named )
			held.push_back( { "name2", m_second_name_saved, true } );
	}

	// the game takes the second player's name from name2 only when name2 changes, never when
	// the player joins (it joins as "split"). while renamed it leaves the game's config, so a
	// runner's name is never saved there; GameConfig writes the player's own (docs/re/coop.md).
	bool EngineBridge::name_second_player( const char* name ) {
		if( m_hooks_removed || !m_second_name ) {
			m_second_named = false;
			return false;
		}

		char command[ 64 ];

		// no name: the player's own setting comes back.
		if( !name ) {
			if( !m_second_named )
				return true;

			m_second_named          = false;
			m_second_name->m_nFlags = m_second_name_flags;

			return second_player_name_command( m_second_name_saved.c_str( ), command, sizeof( command ) ) &&
			       run_command( command );
		}

		if( !second_player_name_command( name, command, sizeof( command ) ) )
			return false;

		// the first name keeps what the player had set.
		if( !m_second_named ) {
			m_second_named      = true;
			m_second_name_saved = m_second_name->GetString( );
			m_second_name_flags = m_second_name->m_nFlags;
			m_second_name->m_nFlags &= ~sdk::FCVAR_ARCHIVE;
		}

		// already its name; or name2 already holds it (a player that joined
		// since), which only a change makes the game send.
		std::string_view wanted{ command + 7 };  // name2 "<name>"
		wanted.remove_suffix( 1 );

		sdk::player_info_t info{ };
		if( m_engine_client && m_engine_client->GetPlayerInfo( 2, &info ) && info.name == wanted )
			return true;

		if( m_second_name->GetString( ) == wanted ) {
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

	coop_partner_t EngineBridge::coop_partner( ) const noexcept {
		return m_coop.partner( );
	}

	std::int32_t EngineBridge::coop_partner_protocol( ) const noexcept {
		return m_coop.protocol( );
	}

	bool EngineBridge::set_player_fade( std::int32_t player, bool shown ) noexcept {
		return !m_hooks_removed && m_level.loaded( ) && m_player_fade.set( player, shown );
	}

	bool EngineBridge::show_ghost_model( const player_pose_t* pose ) {
		if( !pose || m_hooks_removed || !m_engine_client ) {
			m_player_model.hide( );
			return false;
		}

		const std::int32_t index = slot_player( m_game_state->m_splitscreen, controlled_slot( ),
		                                        m_engine_client->GetLocalPlayer( ) );

		return m_player_model.show( *pose, m_guest.player_entity( index ), robot( ) );
	}

	// the rules time coop levels this way only in a coop session out of
	// challenge mode; splitscreen is a coop session too. a demo of one isn't.
	bool EngineBridge::coop_level_timed( ) const noexcept {
		return m_role != coop_role_t::none && !m_game_state->m_demo_playback && !challenge_mode( );
	}

	// playvideo_end_level_transition <video> <time>: the server sends it to every player as
	// the level ends; the transition is the first one. a coop loading video never starts:
	// the game's callback would only open its panel, which nothing else waits on.
	void EngineBridge::transition_video_command( const sdk::CCommand& command ) {
		EngineBridge* bridge = m_instance;
		if( !bridge )
			return;

		if( !bridge->m_hooks_removed && bridge->m_coop_level.transition( bridge->coop_level_timed( ) ) )
			bridge->m_events->dispatch(
			    coop_level_transition_event_t{ bridge->m_level.map( ), bridge->current_tick( ) } );

		if( !bridge->m_hooks_removed && command.ArgC( ) > 1 && coop_loading_video( command.Arg( 1 ) ) ) {
			console_detail( "[p2sr] coop: kept the loading video %s off\n", command.Arg( 1 ) );
			return;
		}

		bridge->m_transition_video.call_original( command );
	}

	// stop_transition_videos_fadeout <time>: the server sends it to each player once the level's start fade begins.
	void EngineBridge::transition_fadeout_command( const sdk::CCommand& command ) {
		EngineBridge* bridge = m_instance;
		if( !bridge )
			return;

		const sdk::C_Portal_Player* player = bridge->m_guest.own_player( );
		const bool                  alive  = player && sdk::C_Portal_Player::fields( ).m_lifeState.known( ) &&
		                   player->m_lifeState( ) == sdk::LIFE_ALIVE;
		if( !bridge->m_hooks_removed && bridge->m_coop_level.fadeout( alive, bridge->coop_level_timed( ) ) )
			bridge->coop_level_resumes( );

		bridge->m_transition_fadeout.call_original( command );
	}

	// playvideo_exitcommand_nointerrupt <video> <exit command>: a logic_playmovie's movie, live or replayed
	// from a demo. the AMC intro opens as the game opens it, then stopvideos closes it at once, which runs its
	// exit command. called directly: the engine refuses a queued stopvideos from a command the server sent.
	void EngineBridge::intro_video_command( const sdk::CCommand& command ) {
		EngineBridge* bridge = m_instance;
		if( !bridge )
			return;

		bridge->m_intro_video.call_original( command );

		const bool video = command.ArgC( ) >= 2 && equal_without_case( command.Arg( 1 ), coop_intro_video );
		if( bridge->m_hooks_removed || !video )
			return;

		if( const sdk::ConCommand* const stop = code_command( bridge->m_interfaces.cvar( ), "stopvideos" ) ) {
			stop->m_fnCommandCallback( command );
			console_detail( "[p2sr] coop: stopped the intro video %s\n", command.Arg( 1 ) );
		}
	}

	// every ConVar set anywhere reaches this, changed or not: one compare for all but ss_force_primary_fullscreen,
	// which the local player sets to 0 at each of its spawns.
	void EngineBridge::transition_variable_changed( void* variable, const char*, float ) {
		EngineBridge* bridge = active( );
		if( !bridge || !bridge->m_primary_fullscreen || sdk::ConVar::of( variable ) != bridge->m_primary_fullscreen )
			return;

		if( bridge->m_coop_level.fullscreen( bridge->m_primary_fullscreen->GetInt( ), bridge->coop_level_timed( ) ) )
			bridge->coop_level_resumes( );
	}

	void EngineBridge::coop_level_resumes( ) {
		// the guest is in: the host asks at once what it runs.
		m_host_poll = 0;
		m_events->dispatch( coop_level_resume_event_t{ m_level.map( ), current_tick( ) } );
	}

	void EngineBridge::coop_frame( bool playing ) {
		const float now = std::chrono::duration< float >( std::chrono::steady_clock::now( ) - m_coop_epoch ).count( );

		// the host sees its guest's player on the server; a guest only counts the time it plays. a coop
		// demo looks like a guest's game, but nobody plays it.
		const coop_role_t role    = m_game_state->m_demo_playback ? coop_role_t::none : m_role;
		const bool        present = role == coop_role_t::host ? m_server_players[ 1 ].m_known : playing;
		m_coop.frame( role, m_game_state->m_splitscreen, present, now );

		if( role == coop_role_t::guest && playing )
			guest_frame( );
	}

	// a guest's events from its own client entities. the server sends the local player its statistics (the
	// seconds taken as the exact float it holds) and every client the end node's skin, a snapshot late.
	void EngineBridge::guest_frame( ) {
		const sdk::C_Portal_Player* player = m_guest.own_player( );
		if( !player )
			return;

		const std::int32_t tick     = current_tick( );
		const float        interval = m_game_state->m_interval_per_tick;
		const bool         timed    = m_guest.fires( event_t::cm_timer_start );

		// the client's tick follows the server tick of the snapshots it gets, so the tick the count
		// began is this one less the count.
		if( timed )
			apply_cm_timer( m_cm_timer.sample( challenge_mode( ), player->fNumSecondsTaken( ), tick, interval ) );

		if( m_guest.fires( event_t::portal_placed ) )
			m_guest.report_portals( player, tick );

		if( !m_guest.fires( event_t::cm_flags ) )
			return;

		// both flags in: the game ended the run, and the statistic stopped with it. ScoreboardTempUpdate may
		// never come.
		const player_flags_t before = m_flags_touched;
		const bool           ended  = m_guest.report_flags( player, tick, m_flags_touched );
		if( ended && timed && challenge_mode( ) )
			apply_cm_timer( m_cm_timer.finish( player->fNumSecondsTaken( ), tick, interval ),
			                { finish_source_t::flag, guest_finisher( before ) } );
	}

	bool EngineBridge::portal_gun( std::int32_t slot, portal_gun_t& out ) const noexcept {
		out = { };
		if( m_hooks_removed || !m_engine_client || !m_game_state->m_map[ 0 ] )
			return false;

		const std::int32_t local = m_engine_client->GetLocalPlayer( );
		return m_guest.portal_gun( slot_player( m_game_state->m_splitscreen, slot, local ), out );
	}

	// the host's half of the channel, once per server tick: read the
	// guest's setting now and then, and say hello once it says P2SR.
	void EngineBridge::coop_game_frame( ) {
		const bool online_host = m_role == coop_role_t::host && !m_game_state->m_splitscreen;
		if( !online_host || !m_engine_server || !m_server_globals )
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
		std::snprintf( line, sizeof( line ), "%s %d", coop_hello_name, coop_protocol );
		m_engine_server->ClientCommand( m_server_globals->pEdicts + guest_client, "%s", line );
	}

	bool EngineBridge::linked( coop_role_t role ) const noexcept {
		return !m_hooks_removed && m_role == role && m_coop.partner( ) == coop_partner_t::p2sr;
	}

	bool EngineBridge::send_coop_sync( const char* line ) {
		if( !linked( coop_role_t::host ) || !coop_line_safe( line ) )
			return false;

		// the guest is on the server.
		if( !m_engine_server || !m_server_active || !m_server_globals || !player_entity( 1 ) )
			return false;

		char command[ max_coop_line + 32 ];
		std::snprintf( command, sizeof( command ), "%s %s", coop_sync_name, line );
		m_engine_server->ClientCommand( m_server_globals->pEdicts + guest_client, "%s", command );

		return true;
	}

	// setinfo, only when the value changes: each change goes to the server.
	bool EngineBridge::set_user_setting( const char* name, const char* value ) {
		const sdk::ConVar* current = m_commands.find_variable( name );
		if( current && std::strcmp( current->GetString( ), value ) == 0 )
			return true;

		char      command[ max_coop_line + 64 ];
		const int written = std::snprintf( command, sizeof( command ), "setinfo %s \"%s\"", name, value );

		return written > 0 && static_cast< std::size_t >( written ) < sizeof( command ) && run_command( command );
	}

	bool EngineBridge::set_coop_setting( const char* name, const char* value ) {
		if( !linked( coop_role_t::host ) && !linked( coop_role_t::guest ) )
			return false;

		const bool safe = coop_line_safe( name ) && coop_line_safe( value ) && !std::strchr( name, ' ' );
		return safe && set_user_setting( name, value );
	}

	const char* EngineBridge::coop_partner_setting( const char* name ) const {
		if( m_hooks_removed || !m_coop.host_reads_settings( ) || !m_engine_server || !m_server_active )
			return "";

		// one this client doesn't know was never set by the partner's either.
		if( !name || !m_commands.find_variable( name ) )
			return "";

		const char* value = m_engine_server->GetClientConVarValue( guest_client, name );
		return value ? value : "";
	}

	// the official coop result reaches every player, host and guest, as the level ends: the timer stops
	// finished with the time the game sent. the game sends it only inside a match session that never had cheats
	// on (docs/re/coop.md), so the flags finish the timer first and this only finishes one still running.
	void EngineBridge::on_scoreboard( std::int32_t portals, std::int32_t centiseconds ) {
		m_scoreboard_portals      = portals;
		m_scoreboard_centiseconds = centiseconds;

		if( m_role == coop_role_t::none || !challenge_mode( ) )
			return;

		const bool host = m_role == coop_role_t::host;
		if( !( host ? hooked( event_t::cm_timer_stop ) : m_guest.fires( event_t::cm_timer_stop ) ) )
			return;

		const std::int32_t ticks = ticks_from_centiseconds( centiseconds, m_game_state->m_interval_per_tick );
		apply_cm_timer( m_cm_timer.finish_ticks( ticks, current_tick( ) ), { finish_source_t::result } );
	}

	// ScoreboardTempUpdate is two longs, portals then centiseconds, in the
	// bf_read the engine just started on the message's bytes.
	bool EngineBridge::DispatchUserMessage( sdk::IBaseClientDLL* client, int type, void* data ) {
		EngineBridge* bridge  = active( );
		const auto*   message = static_cast< const sdk::bf_read* >( data );
		std::int32_t  values[ 2 ]{ -1, -1 };

		if( bridge && message && type == sdk::ScoreboardTempUpdate ) {
			if( message->m_pData && message->m_nDataBytes == sizeof( values ) )
				std::memcpy( values, message->m_pData, sizeof( values ) );
		}

		// a subtitle that shows elsewhere.
		if( bridge && message && bridge->m_captions.take( type, *message ) )
			return true;

		const bool result = m_DispatchUserMessage.original( client, type, data );

		if( values[ 1 ] >= 0 && m_instance == bridge )
			bridge->on_scoreboard( values[ 0 ], values[ 1 ] );

		return result;
	}

	// p2sr_coop_hello <protocol>: from a P2SR host, silently.
	void EngineBridge::coop_hello_command( const sdk::CCommand& command ) {
		EngineBridge* bridge = m_instance;
		std::int32_t  protocol{ };
		if( bridge && command.ArgC( ) == 2 && parse_coop_protocol( command.Arg( 1 ), protocol ) )
			bridge->m_coop.guest_hello( protocol );
	}

	bool EngineBridge::send_coop_ask( const char* line ) {
		if( !linked( coop_role_t::guest ) || !coop_line_safe( line ) )
			return false;

		// cmd sends the line to the server as it is, whatever this game knows.
		char      command[ max_coop_line + 32 ];
		const int written = std::snprintf( command, sizeof( command ), "cmd %s %s", coop_ask_name, line );

		return written > 0 && static_cast< std::size_t >( written ) < sizeof( command ) && run_command( command );
	}

	// p2sr_coop_ask <arguments>: the P2SR guest's request, run by this host's
	// server; anywhere else it does nothing, silently.
	void EngineBridge::coop_ask_command( const sdk::CCommand& command ) {
		EngineBridge* bridge = active( );
		if( !bridge || !bridge->linked( coop_role_t::host ) || !bridge->m_coop_ask_listener )
			return;

		const arguments_t arguments{ command };
		bridge->m_coop_ask_listener( bridge->m_coop_ask_context, arguments.m_count, arguments.m_values );
	}

	// p2sr_coop_sync <arguments>: a P2SR host's line for the guest's listener.
	void EngineBridge::coop_sync_command( const sdk::CCommand& command ) {
		EngineBridge* bridge = active( );
		if( !bridge || !bridge->linked( coop_role_t::guest ) || !bridge->m_coop_sync_listener )
			return;

		const arguments_t arguments{ command };
		bridge->m_coop_sync_listener( bridge->m_coop_sync_context, arguments.m_count, arguments.m_values );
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

	bool EngineBridge::connection_warning( ) const {
		if( m_hooks_removed || !m_engine_client )
			return false;

		sdk::INetChannelInfo* const server = m_engine_client->GetNetChannelInfo( );
		return server && server->IsTimingOut( );
	}

	void EngineBridge::print_coop_status( print_fn_t print, void* context ) const {
		if( m_role == coop_role_t::none )
			return;

		char line[ 256 ];

		if( m_coop.partner( ) == coop_partner_t::p2sr )
			std::snprintf( line, sizeof( line ), "[p2sr]   coop           %s, partner p2sr (protocol %d)",
			               coop_role_name( m_role ), m_coop.protocol( ) );
		else
			std::snprintf( line, sizeof( line ), "[p2sr]   coop           %s, partner %s", coop_role_name( m_role ),
			               coop_partner_name( m_coop.partner( ) ) );

		print( context, line );

		if( m_role == coop_role_t::guest )
			print( context, "[p2sr]   coop guest     entity_input, player_spawn and crouch_fly need the server, so "
			                "they are off as a guest" );
	}

}

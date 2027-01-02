#include "engine_bridge.h"

#include "console.h"
#include "game_modules.h"
#include "interface_factory.h"
#include "matchmaking/match_framework.h"
#include "player_size.h"
#include "server/game_rules.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

// what the server tells the bridge: its ticks, the players, the challenge mode
// timer, entity inputs, portals, user commands and the end flags.

namespace p2sr {
	namespace {
		float normalised_move( float move, const sdk::ConVar* speed ) noexcept {
			// the game's own speed when the cvar can't be read.
			const float maximum = speed && speed->GetFloat( ) > 0.0f ? speed->GetFloat( ) : walk_speed;
			return std::clamp( move / maximum, -1.0f, 1.0f );
		}
	}

	void EngineBridge::GameFrame( sdk::IServerGameDLL* server, bool simulating ) {
		EngineBridge* bridge = active( );

		// before the hub's script runs: a match session opened since our list was written.
		if( bridge && bridge->m_finished_courses.written( ) && bridge->m_finished_courses.session( ) )
			bridge->put_back_courses( );

		m_GameFrame.original( server, simulating );

		bridge = active( );
		if( !bridge )
			return;

		// a paused server calls GameFrame without simulating; nothing moved.
		if( !simulating ) {
			++bridge->m_idle_ticks;
			return;
		}

		bridge->on_game_frame( );
	}

	void EngineBridge::on_game_frame( ) {
		m_server_active = true;
		m_server_seen   = true;

		if( !m_level.loaded( ) )
			return;

		coop_game_frame( );

		// a coop run's start that was kept back and is due now.
		const std::int32_t tick = m_server_globals->tickcount;
		if( void* rules = m_run_start.due( tick ) )
			start_run( static_cast< sdk::CPortalMPGameRules* >( rules ) );

		// the savestate of a level's start comes before the run's.
		const bool rushes = m_start_hold.held( ) ? m_start_hold.hurries( tick ) : m_run_start.hurries( tick );
		m_rush.wait_for_run( { m_start_hold.held( ), m_run_start.waits( ), rushes } );
		sample_players( tick );

		// a placement is only told from any other opening by its count.
		if( hooked( event_t::portal_placed ) )
			m_gameplay.look_at_portals( *m_server_globals );

		if( !m_start_hold.held( ) )
			sample_timer( tick );

		m_events->dispatch( server_tick_event_t{ tick } );
	}

	void EngineBridge::sample_timer( std::int32_t tick ) {
		if( hooked( event_t::cm_timer_start ) && !m_run_start.waits( ) )
			apply_cm_timer(
			    m_cm_timer.sample( challenge_mode( ), seconds_taken( ), tick, m_server_globals->interval_per_tick ) );
	}

	// after a held start the player and the timer are there already: read at once, as the first tick after a load
	// counts late. alone the player is there before the timer starts, and a coop run starts before its robots drop.
	void EngineBridge::read_late_start( std::int32_t tick ) {
		if( m_role == coop_role_t::none ) {
			sample_players( tick );
			sample_timer( tick );
		}
		else {
			sample_timer( tick );
			sample_players( tick );
		}
	}

	void EngineBridge::sample_players( std::int32_t tick ) {
		for( std::int32_t number = 0; number < 2; ++number ) {
			player_state_t&   player = m_server_players[ number ];
			sdk::CBasePlayer* entity = player_entity( number );
			if( entity )
				check_found_fields( );

			if( !entity || !sdk::CBaseEntity::fields( ).movement_known( ) ) {
				player                   = player_state_t{ };
				m_alive[ number ]        = false;
				m_buttons_seen[ number ] = 0;

				if( number < m_server_globals->maxClients )
					m_gameplay.sample_crouch_fly( number, nullptr, tick );

				continue;
			}

			// the first player came in.
			if( number == 0 && !player.m_known )
				m_start_hold.player_came( tick );

			// the player as this tick left it.
			const std::uint32_t flags   = entity->m_fFlags( );
			const auto&         command = entity->m_LastCmd( );
			player.m_position           = entity->m_vecAbsOrigin( );
			player.m_velocity           = entity->m_vecAbsVelocity( );
			player.m_angles             = { command.viewangles.x, command.viewangles.y, command.viewangles.z };
			player.m_buttons            = command.buttons;
			player.m_forward_move       = normalised_move( command.forwardmove, m_forward_speed );
			player.m_side_move          = normalised_move( command.sidemove, m_side_speed );
			player.m_grounded           = ( flags & sdk::FL_ONGROUND ) != 0;
			player.m_ducked             = ( flags & sdk::FL_DUCKING ) != 0;
			player.m_known              = true;

			// several ticks can run in one frame; each one's last command counts.
			m_buttons_seen[ number ] |= player.m_buttons;

			// a spawn is the step from not alive (or not there) to alive; one of a start kept back is told after it.
			const bool alive = entity->m_lifeState( ) == sdk::LIFE_ALIVE && !m_start_hold.held( );
			if( alive && !m_alive[ number ] )
				m_events->dispatch( player_spawn_event_t{ number, tick } );

			m_alive[ number ] = alive;

			const bool readable = hooked( event_t::crouch_fly );
			if( m_gameplay.sample_crouch_fly( number, readable ? &entity->m_hTractorBeam( ) : nullptr, tick ) )
				m_events->dispatch( crouch_fly_event_t{ number, tick } );
		}
	}

	void EngineBridge::apply_cm_timer( const cm_timer_change_t& change, const cm_finish_t& finish ) {
		if( change.m_stopped && change.m_finished )
			m_gameplay.finished( finish, change.m_stop_tick );

		if( change.m_stopped )
			m_events->dispatch( cm_timer_stop_event_t{ change.m_stop_tick, change.m_ticks, change.m_finished } );

		if( change.m_started )
			m_events->dispatch( cm_timer_start_event_t{ change.m_start_tick } );
	}

	namespace {
		// only the numbers: the game reads those, and the text stays as it was.
		void write_switch( sdk::ConVar* variable, bool on ) noexcept {
			if( !variable )
				return;

			sdk::ConVar& holder = variable->holder( );
			holder.m_nValue     = on ? 1 : 0;
			holder.m_fValue     = on ? 1.0f : 0.0f;
		}
	}

	void EngineBridge::set_community_coop( bool coop ) noexcept {
		write_switch( m_commands.find_variable( "cm_is_current_community_map_coop" ), coop );
	}

	void EngineBridge::challenge_at_level_init( const char* map, bool challenge ) noexcept {
		std::snprintf( m_challenge_map, sizeof( m_challenge_map ), "%s", map ? map : "" );
		m_challenge_at_init = challenge;
	}

	// the end flags' spawner reads sv_bonus_challenge's integer straight from the variable
	// during level init (docs/re/engine_events.md), so writing the value fields is enough. the
	// text stays: the console set at level start then puts it in step and tells a guest.
	bool EngineBridge::LevelInit( sdk::IServerGameDLL* server, const char* map, const char* entities,
	                              const char* old_level, const char* landmark, bool load_game, bool background ) {
		EngineBridge* bridge = active( );
		const bool    named  = bridge && map && bridge->m_challenge_map[ 0 ];
		if( named && std::strcmp( map, bridge->m_challenge_map ) == 0 )
			write_switch( bridge->m_commands.find_variable( "sv_bonus_challenge" ), bridge->m_challenge_at_init );

		// the portals are others from here on.
		if( bridge )
			bridge->m_gameplay.look_again( );

		return m_LevelInit.original( server, map, entities, old_level, landmark, load_game, background );
	}

	bool EngineBridge::AcceptInput( sdk::CBaseEntity* entity, const char* input, sdk::CBaseEntity* activator,
	                                sdk::CBaseEntity* caller, sdk::variant_t value, int output ) {
		report_input( entity, input, value, activator );
		finish_at_exit( entity, input );

		return m_AcceptInput.original( entity, input, activator, caller, value, output );
	}

	void EngineBridge::report_input( sdk::CBaseEntity* entity, const char* input, const sdk::variant_t& value,
	                                 const sdk::CBaseEntity* activator ) {
		// the input is reported before it runs, as the entity may remove itself.
		// nothing is formatted while no one listens.
		EngineBridge* bridge = active( );
		if( !bridge )
			return;

		const bool watched  = bridge->m_server_globals && bridge->m_gameplay.listened( );
		const bool listened = bridge->m_events->listener_count( event_t::entity_input ) != 0;
		if( !watched && !listened )
			return;

		entity->find_fields( );
		if( !sdk::CBaseEntity::fields( ).names_known( ) )
			return;

		if( watched )
			bridge->m_gameplay.input( *bridge->m_server_globals, *entity, input, value, activator );

		if( !listened )
			return;

		const char* target_name = entity->m_iName( );
		const char* class_name  = entity->m_iClassname( );
		char        parameter[ 256 ];
		format_variant( value, parameter, sizeof( parameter ) );

		// the event has no null texts.
		entity_input_event_t event{ };
		event.m_target_name = target_name ? target_name : "";
		event.m_class_name  = class_name ? class_name : "";
		event.m_input_name  = input ? input : "";
		event.m_parameter   = parameter;
		event.m_tick        = bridge->current_tick( );
		bridge->m_events->dispatch( event );
	}

	// nine chambers have no end flags, so their run ends at the level's exit (docs/re/engine_events.md).
	void EngineBridge::finish_at_exit( sdk::CBaseEntity* entity, const char* input ) {
		EngineBridge* bridge = active( );
		if( !bridge )
			return;

		entity->find_fields( );
		if( !sdk::CBaseEntity::fields( ).names_known( ) || !ends_level( entity->m_iClassname( ), input ) )
			return;

		// in coop only the flags end a run.
		if( !bridge->run_ended( 0 ) )
			return;

		// where the flags already stopped the timer, this only keeps another attempt from starting.
		const float interval = bridge->m_server_globals->interval_per_tick;
		const bool  alone    = bridge->m_role == coop_role_t::none;
		bridge->apply_cm_timer( bridge->m_cm_timer.exit( bridge->seconds_taken( ), bridge->current_tick( ), interval ),
		                        { finish_source_t::exit, alone ? actor_t::first : actor_t::unknown } );
	}

	void EngineBridge::set_run_start( std::int32_t tick ) noexcept {
		if( m_StartRun.installed( ) )
			m_run_start.want( tick );
	}

	std::int32_t EngineBridge::run_start( ) const noexcept {
		return m_run_start.wanted( );
	}

	bool EngineBridge::run_start_waits( ) const noexcept {
		return m_run_start.waits( );
	}

	player_state_t EngineBridge::server_player( std::int32_t player ) const noexcept {
		return m_server_active && ( player == 0 || player == 1 ) ? m_server_players[ player ] : player_state_t{ };
	}

	std::int32_t EngineBridge::ticks_to_start( ) const noexcept {
		const std::int32_t ticks = m_start_hold.step( current_tick( ) );
		if( !m_start_hold.lands( ) || m_role == coop_role_t::none )
			return ticks;

		// both robots' games ask for a coop run, which takes frames: a tick each, as in a level played from its load.
		if( m_StartRun.installed( ) && !m_run_start.asked_for( ) )
			return 1;

		// the drop follows it, so that isn't on the same tick each time either. until then the robots aren't alive.
		sdk::CBasePlayer* const robot   = player_entity( 0 );
		const bool              dropped = robot && robot->m_lifeState( ) == sdk::LIFE_ALIVE;

		return dropped ? 0 : ( std::max )( ticks, 1 );
	}

	void EngineBridge::StartRun( sdk::CPortalMPGameRules* rules ) {
		EngineBridge* bridge = active( );
		if( !bridge ) {
			m_StartRun.original( rules );
			return;
		}

		// kept back: on_game_frame starts it when it is due.
		if( !bridge->m_run_start.keep( rules, bridge->current_tick( ) ) )
			bridge->start_run( rules );
	}

	bool EngineBridge::marks_unsaved( ) const noexcept {
		return m_StartRun.installed( ) && m_unsaved_marks.installed( );
	}

	bool EngineBridge::set_finished_courses( std::int32_t count ) {
		// looked up by the first who asks for it.
		if( count != FinishedCourses::off && m_StartRun.installed( ) && !m_finished_courses.ready( ) ) {
			const auto                  complete = sdk::CPortalMPGameRules::IsPlayerLevelComplete.find( );
			const auto                  offset   = complete.mark( 1 ).value< std::int32_t >( );
			const auto                  rules    = complete.mark( 2 ).lead( ).as< void* const* >( );
			const sdk::InterfaceFactory matchmaking{ sdk::matchmaking( ) };

			m_finished_courses.use( rules, offset, matchmaking.get< sdk::IMatchFramework >( ) );
		}

		return m_finished_courses.want( count );
	}

	std::int32_t EngineBridge::finished_courses( ) const noexcept {
		return m_finished_courses.wanted( );
	}

	// the hub is as the game marked it again. it says so once, as the list isn't ours any more then.
	void EngineBridge::put_back_courses( ) {
		const bool splitscreen = m_engine_client && m_engine_client->IsSplitScreenActive( );

		if( m_finished_courses.put_back( { m_level.map( ), server_here( ), splitscreen } ) )
			console_print( "[p2sr] the hub has every course finished again, tick %d\n", current_tick( ) );
	}

	// in split screen the game's start marks every map as finished. the hub's script reads that a second later.
	void EngineBridge::start_run( sdk::CPortalMPGameRules* rules ) {
		m_unsaved_marks.begin( );
		m_StartRun.original( rules );

		if( const std::int32_t kept_back = m_unsaved_marks.end( ) )
			console_print( "[p2sr] this level's start saves no finished coop maps (%d kept back), tick %d\n", kept_back,
			               current_tick( ) );

		if( !m_finished_courses.on( ) || !FinishedCourses::hub( m_level.map( ) ) )
			return;

		const bool splitscreen = m_engine_client && m_engine_client->IsSplitScreenActive( );
		const int  tick        = current_tick( );

		if( const char* why = m_finished_courses.write( rules, { m_level.map( ), server_here( ), splitscreen } ) ) {
			console_print( "[p2sr] the hub's finished courses weren't set: %s, tick %d\n", why, tick );
			return;
		}

		const int count = m_finished_courses.wanted( );
		if( count == 0 )
			console_print( "[p2sr] no course counts as finished in this hub, tick %d\n", tick );
		else
			console_print( "[p2sr] courses 1 to %d count as finished in this hub, tick %d\n", count, tick );
	}

	std::int32_t EngineBridge::portals_placed( std::int32_t number ) const noexcept {
		sdk::CBasePlayer* player = player_entity( number );
		return player && sdk::CBasePlayer::fields( ).iNumPortalsPlaced.known( ) ? player->iNumPortalsPlaced( ) : 0;
	}

	// the placement step credits the owner's portals placed statistic only
	// when the portal really moved, so a change in a player's count is a
	// placement by that player.
	void EngineBridge::PlaceAfterShot( sdk::CProp_Portal* portal ) {
		EngineBridge* bridge = active( );
		const bool    watch =
		    bridge && bridge->hooked( event_t::portal_placed ) &&
		    ( bridge->m_events->listener_count( event_t::portal_placed ) || bridge->m_gameplay.listened( ) );
		std::int32_t before[ 2 ]{ };

		if( watch ) {
			for( std::int32_t number = 0; number < 2; ++number )
				before[ number ] = bridge->portals_placed( number );
		}

		m_PlaceAfterShot.original( portal );

		if( !watch || m_instance != bridge )
			return;

		// the first portal shows where its fields are.
		portal->find_fields( );
		if( !sdk::CProp_Portal::fields( ).placement_known( ) ) {
			bridge->turn_off( event_t::portal_placed,
			                  "engine bridge: the portal's fields weren't found; portal_placed is off" );
			return;
		}

		for( std::int32_t number = 0; number < 2; ++number ) {
			if( bridge->portals_placed( number ) <= before[ number ] )
				continue;

			bridge->m_gameplay.portal_shot( portal );

			const std::int32_t which = portal->m_bIsPortal2( ) ? 1 : 0;
			bridge->m_events->dispatch(
			    portal_placed_event_t{ number, which, portal->m_vDelayedPosition( ), bridge->current_tick( ) } );
		}
	}

	bool EngineBridge::set_command_source( std::int32_t player, command_source_fn_t source, void* context ) noexcept {
		if( player < 0 || player > 1 || !m_ProcessUsercmds.installed( ) )
			return false;

		m_command_sources[ player ] = { source, source ? context : nullptr };
		return true;
	}

	// a batch of user commands reaches a player before the server runs them
	// (docs/re/input_hud.md); their buttons wait for the next snapshot.
	void EngineBridge::ProcessUsercmds( sdk::CBasePlayer* player, sdk::CUserCmd* commands, int count, int total,
	                                    int dropped, bool paused ) {
		EngineBridge*      bridge = active( );
		const std::int32_t number = bridge && bridge->m_level.loaded( ) ? bridge->player_number( player ) : -1;
		if( number >= 0 ) {
			// a source writes the player's commands itself.
			const command_source_t& source = bridge->m_command_sources[ number ];
			if( source.m_source )
				replace_commands( commands, total, source.m_source, source.m_context );

			bridge->m_buttons_seen[ number ] |= batch_buttons( commands, count, total, dropped, paused );
		}

		m_ProcessUsercmds.original( player, commands, count, total, dropped, paused );
	}

	// the end flags' touch handler runs while a player touches them; the first touch per player
	// per level is the event. the timer stops inside this call too: in single player the game
	// submits its time from it, in coop both players' flags are in with the second one's.
	void EngineBridge::Touch( sdk::CChallengeModeEndNode* node, sdk::CBaseEntity* other ) {
		EngineBridge* bridge = active( );
		if( !bridge ) {
			m_Touch.original( node, other );
			return;
		}

		// read before the game's own handler, which may change both.
		const std::int32_t player   = bridge->player_number( other );
		const bool         sad_horn = bridge->m_sad_horn.known( ) && bridge->m_sad_horn.of( node ) != 0;

		if( player >= 0 && !bridge->m_flags_touched[ player ] ) {
			bridge->m_flags_touched[ player ] = true;
			bridge->m_events->dispatch( cm_flags_event_t{ player, bridge->current_tick( ) } );
		}

		m_Touch.original( node, other );

		if( m_instance == bridge && !sad_horn && bridge->run_ended( player ) )
			bridge->apply_cm_timer( bridge->m_cm_timer.finish( bridge->seconds_taken( ), bridge->current_tick( ),
			                                                   bridge->m_server_globals->interval_per_tick ),
			                        { finish_source_t::flag, player_actor( player ) } );
	}

	bool EngineBridge::run_ended( std::int32_t player ) const noexcept {
		if( !challenge_mode( ) || !hooked( event_t::cm_timer_stop ) )
			return false;

		if( m_role == coop_role_t::none )
			return player == 0;

		return player >= 0 && m_flags_touched[ 0 ] && m_flags_touched[ 1 ];
	}
}

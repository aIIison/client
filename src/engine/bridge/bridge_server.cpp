#include "engine_bridge.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

// what the server tells the bridge: its ticks, the players, the challenge mode
// timer, entity inputs, portals, user commands and the end flags.

namespace p2sr {
	namespace {
		// Portal 2's default cl_forwardspeed and cl_sidespeed, used when the
		// cvars can't be read.
		constexpr float default_move_speed{ 175.0f };

		// host_timescale while a wait goes by faster.
		constexpr float hurried_speed{ 10.0f };

		float normalised_move( float move, const ConVar* speed ) noexcept {
			const float maximum = speed && speed->GetFloat( ) > 0.0f ? speed->GetFloat( ) : default_move_speed;
			return std::clamp( move / maximum, -1.0f, 1.0f );
		}
	}

	void P2SR_THISCALL_HOOK EngineBridge::GameFrame( void* self P2SR_EDX, bool simulating ) {
		m_original_game_frame.load( std::memory_order_acquire )( self, simulating );

		// a paused server calls GameFrame without simulating; nothing moved.
		EngineBridge* bridge = active( );
		if( bridge && simulating )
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
			m_original_coop_start.load( std::memory_order_acquire )( rules );

		// the savestate of a level's start comes before the run's.
		const std::int32_t frame = hurried_frame_ticks( );
		hurry( m_start_hold.held( ) ? m_start_hold.hurries( tick, frame ) : m_run_start.hurries( tick, frame ) );
		sample_players( tick );

		if( !m_start_hold.held( ) )
			sample_timer( tick );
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
				m_crouch_fly[ number ]   = CrouchFlyTracker{ };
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
			player.m_grounded           = ( flags & sdk::entity_flag_on_ground ) != 0;
			player.m_ducked             = ( flags & sdk::entity_flag_ducking ) != 0;
			player.m_known              = true;

			// several ticks can run in one frame; each one's last command counts.
			m_buttons_seen[ number ] |= player.m_buttons;

			// a spawn is the step from not alive (or not there) to alive; one of a start kept back is told after it.
			const bool alive = entity->m_lifeState( ) == 0 && !m_start_hold.held( );
			if( alive && !m_alive[ number ] )
				m_events->dispatch( player_spawn_event_t{ number, tick } );

			m_alive[ number ] = alive;

			sample_crouch_fly( number, entity, tick );
		}
	}

	void EngineBridge::sample_crouch_fly( std::int32_t number, sdk::CBasePlayer* player, std::int32_t tick ) {
		if( !hooked( event_t::crouch_fly ) )
			return;

		const sdk::tractor_beam_t& beam = player->m_hTractorBeam( );
		if( m_crouch_fly[ number ].sample( beam.m_count, beam.m_handle ) )
			m_events->dispatch( crouch_fly_event_t{ number, tick } );
	}

	void EngineBridge::apply_cm_timer( const cm_timer_change_t& change ) {
		if( change.m_stopped )
			m_events->dispatch( cm_timer_stop_event_t{ change.m_stop_tick, change.m_ticks, change.m_finished } );

		if( change.m_started )
			m_events->dispatch( cm_timer_start_event_t{ change.m_start_tick } );
	}

	void EngineBridge::challenge_at_level_init( const char* map, bool challenge ) noexcept {
		std::snprintf( m_challenge_map, sizeof( m_challenge_map ), "%s", map ? map : "" );
		m_challenge_at_init = challenge;
	}

	// the end flags' spawner reads sv_bonus_challenge's integer straight from the variable
	// during level init (docs/re/engine_events.md), so writing the value fields is enough. the
	// text stays: the console set at level start then puts it in step and tells a guest.
	bool P2SR_THISCALL_HOOK EngineBridge::LevelInit( void* self P2SR_EDX, const char* map, const char* entities,
	                                                 const char* old_level, const char* landmark, bool load_game,
	                                                 bool background ) {
		EngineBridge* bridge = active( );
		const bool    named  = bridge && map && bridge->m_challenge_map[ 0 ];
		if( named && std::strcmp( map, bridge->m_challenge_map ) == 0 ) {
			if( ConVar* variable = bridge->m_commands.find_variable( "sv_bonus_challenge" ) ) {
				ConVar* value   = variable->m_pParent ? variable->m_pParent : variable;
				value->m_nValue = bridge->m_challenge_at_init ? 1 : 0;
				value->m_fValue = bridge->m_challenge_at_init ? 1.0f : 0.0f;
			}
		}

		return m_original_level_init.load( std::memory_order_acquire )( self, map, entities, old_level, landmark,
		                                                                load_game, background );
	}

	bool P2SR_THISCALL_HOOK EngineBridge::AcceptInput( sdk::CBaseEntity* self P2SR_EDX, const char* input,
	                                                   void* activator, void* caller, sdk::variant_t value,
	                                                   int output ) {
		report_input( self, input, value );
		finish_at_exit( self, input );

		return m_original_accept_input.load( std::memory_order_acquire )( self, input, activator, caller, value,
		                                                                  output );
	}

	bool P2SR_THISCALL_HOOK EngineBridge::AcceptInputPointer( sdk::CBaseEntity* self P2SR_EDX, const char* input,
	                                                          void* activator, void* caller,
	                                                          const sdk::variant_t* value, int output ) {
		if( value )
			report_input( self, input, *value );

		finish_at_exit( self, input );

		return m_original_accept_input_pointer.load( std::memory_order_acquire )( self, input, activator, caller, value,
		                                                                          output );
	}

	void EngineBridge::report_input( sdk::CBaseEntity* self, const char* input, const sdk::variant_t& value ) {
		// the input is reported before it runs, as the entity may remove itself.
		// nothing is formatted while no one listens.
		EngineBridge* bridge = active( );
		if( !bridge || !bridge->m_events->listener_count( event_t::entity_input ) )
			return;

		self->find_fields( );
		if( !sdk::CBaseEntity::fields( ).names_known( ) )
			return;

		const char* target_name = self->m_iName( );
		const char* class_name  = self->m_iClassname( );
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
	void EngineBridge::finish_at_exit( sdk::CBaseEntity* self, const char* input ) {
		EngineBridge* bridge = active( );
		if( !bridge )
			return;

		self->find_fields( );
		if( !sdk::CBaseEntity::fields( ).names_known( ) || !ends_level( self->m_iClassname( ), input ) )
			return;

		// in coop only the flags end a run.
		if( !bridge->run_ended( 0 ) )
			return;

		// where the flags already stopped the timer, this only keeps another attempt from starting.
		const float interval = bridge->m_server_globals->interval_per_tick;
		bridge->apply_cm_timer(
		    bridge->m_cm_timer.exit( bridge->seconds_taken( ), bridge->current_tick( ), interval ) );
	}

	void EngineBridge::set_run_start( std::int32_t tick ) noexcept {
		if( m_coop_start.installed( ) )
			m_run_start.want( tick );
	}

	std::int32_t EngineBridge::run_start( ) const noexcept {
		return m_run_start.wanted( );
	}

	// the most ticks a frame may run at that speed, going by the length of the last one.
	std::int32_t EngineBridge::hurried_frame_ticks( ) const noexcept {
		constexpr float        some_longer{ 1.25f };
		constexpr std::int32_t at_least{ 12 };

		const float interval = m_server_globals ? m_server_globals->interval_per_tick : default_interval_per_tick;
		const float ticks    = m_frame_time * hurried_speed * some_longer / interval;

		return ( std::max )( at_least, static_cast< std::int32_t >( ticks ) );
	}

	// the values alone, as sv_bonus_challenge's in LevelInit: nothing is said about them, and they are back before
	// the run. the engine heeds the speed only with sv_cheats, which a challenge mode start has off.
	void EngineBridge::hurry( bool on ) noexcept {
		if( on == m_hurries || !m_timescale || !m_cheats )
			return;

		ConVar* value  = m_timescale->m_pParent ? m_timescale->m_pParent : m_timescale;
		ConVar* cheats = m_cheats->m_pParent ? m_cheats->m_pParent : m_cheats;

		if( on )
			m_unhurried_speed = value->m_fValue;

		// its text stays what it was last set to, also meanwhile.
		cheats->m_nValue = on ? 1 : std::atoi( cheats->GetString( ) );
		cheats->m_fValue = static_cast< float >( cheats->m_nValue );

		// one set meanwhile stays.
		if( on || value->m_fValue == hurried_speed ) {
			value->m_fValue = on ? hurried_speed : m_unhurried_speed;
			value->m_nValue = static_cast< int >( value->m_fValue );
		}

		m_hurries = on;
	}

	void P2SR_THISCALL_HOOK EngineBridge::CoopStart( void* self P2SR_EDX ) {
		// kept back: on_game_frame starts it when it is due.
		EngineBridge* bridge = active( );
		if( bridge && bridge->m_run_start.keep( self, bridge->current_tick( ) ) )
			return;

		m_original_coop_start.load( std::memory_order_acquire )( self );
	}

	std::int32_t EngineBridge::portals_placed( std::int32_t number ) const noexcept {
		sdk::CBasePlayer* player = player_entity( number );
		return player && sdk::CBasePlayer::fields( ).iNumPortalsPlaced.known( ) ? player->iNumPortalsPlaced( ) : 0;
	}

	// the placement step credits the owner's portals placed statistic only
	// when the portal really moved, so a change in a player's count is a
	// placement by that player.
	void P2SR_THISCALL_HOOK EngineBridge::PortalPlacement( sdk::CProp_Portal* self P2SR_EDX ) {
		EngineBridge* bridge = active( );
		const bool    watch  = bridge && bridge->hooked( event_t::portal_placed ) &&
		                   bridge->m_events->listener_count( event_t::portal_placed );
		std::int32_t before[ 2 ]{ };

		if( watch ) {
			for( std::int32_t number = 0; number < 2; ++number )
				before[ number ] = bridge->portals_placed( number );
		}

		m_original_portal_placement.load( std::memory_order_acquire )( self );

		if( !watch || m_instance != bridge )
			return;

		// the first portal shows where its fields are.
		self->find_fields( );
		if( !sdk::CProp_Portal::fields( ).placement_known( ) ) {
			bridge->turn_off( event_t::portal_placed,
			                  "engine bridge: the portal's fields weren't found; portal_placed is off" );
			return;
		}

		for( std::int32_t number = 0; number < 2; ++number ) {
			if( bridge->portals_placed( number ) <= before[ number ] )
				continue;

			const std::int32_t portal = self->m_bIsPortal2( ) ? 1 : 0;
			bridge->m_events->dispatch(
			    portal_placed_event_t{ number, portal, self->m_vDelayedPosition( ), bridge->current_tick( ) } );
		}
	}

	bool EngineBridge::set_command_source( std::int32_t player, command_source_fn_t source, void* context ) noexcept {
		if( player < 0 || player > 1 || !m_process_usercmds.installed( ) )
			return false;

		m_command_sources[ player ] = { source, source ? context : nullptr };
		return true;
	}

	// a batch of user commands reaches a player before the server runs them
	// (docs/re/input_hud.md); their buttons wait for the next snapshot.
	void P2SR_THISCALL_HOOK EngineBridge::ProcessUsercmds( void* self P2SR_EDX, sdk::CUserCmd* commands, int count,
	                                                       int total, int dropped, bool paused ) {
		EngineBridge*      bridge = active( );
		const std::int32_t number = bridge && bridge->m_level.loaded( ) ? bridge->player_number( self ) : -1;
		if( number >= 0 ) {
			// a source writes the player's commands itself.
			const command_source_t& source = bridge->m_command_sources[ number ];
			if( source.m_source )
				replace_commands( commands, total, source.m_source, source.m_context );

			bridge->m_buttons_seen[ number ] |= batch_buttons( commands, count, total, dropped, paused );
		}

		m_original_process_usercmds.load( std::memory_order_acquire )( self, commands, count, total, dropped, paused );
	}

	// the end flags' touch handler runs while a player touches them; the first touch per player
	// per level is the event. the timer stops inside this call too: in single player the game
	// submits its time from it, in coop both players' flags are in with the second one's.
	void P2SR_THISCALL_HOOK EngineBridge::EndNodeTouch( void* self P2SR_EDX, void* other ) {
		EngineBridge* bridge = active( );
		if( !bridge ) {
			m_original_end_touch.load( std::memory_order_acquire )( self, other );
			return;
		}

		// read before the game's own handler, which may change both.
		const std::int32_t player   = bridge->player_number( other );
		const bool         sad_horn = bridge->m_sad_horn.known( ) && bridge->m_sad_horn.of( self ) != 0;

		if( player >= 0 && !bridge->m_flags_touched[ player ] ) {
			bridge->m_flags_touched[ player ] = true;
			bridge->m_events->dispatch( cm_flags_event_t{ player, bridge->current_tick( ) } );
		}

		m_original_end_touch.load( std::memory_order_acquire )( self, other );

		if( m_instance == bridge && !sad_horn && bridge->run_ended( player ) )
			bridge->finish_cm_timer( );
	}

	bool EngineBridge::run_ended( std::int32_t player ) const noexcept {
		if( !challenge_mode( ) || !hooked( event_t::cm_timer_stop ) )
			return false;

		if( m_role == coop_role_t::none )
			return player == 0;

		return player >= 0 && m_flags_touched[ 0 ] && m_flags_touched[ 1 ];
	}

	void EngineBridge::finish_cm_timer( ) {
		const float interval = m_server_globals->interval_per_tick;
		apply_cm_timer( m_cm_timer.finish( seconds_taken( ), current_tick( ), interval ) );
	}
}

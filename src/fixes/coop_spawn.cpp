#include "coop_spawn.h"

#include "console.h"
#include "engine_signatures.h"
#include "fixes_signatures.h"
#include "interface_factory.h"
#include "load_screen_delays.h"
#include "text.h"
#include "vmt.h"

#include <cstdio>
#include <cstring>

namespace p2sr {

	namespace {
		// the orange player, the coop host's partner: edict 2.
		constexpr std::int32_t partner_index{ 2 };
		constexpr const char*  paused_image_cvar{ "cl_showpausedimage" };
	}

	CoopSpawn*                              CoopSpawn::m_instance{ };
	std::atomic< CoopSpawn::simulate_fn_t > CoopSpawn::m_original_simulate{ };
	std::atomic< CoopSpawn::command_fn_t >  CoopSpawn::m_original_command{ };
	std::atomic< CoopSpawn::packet_fn_t >   CoopSpawn::m_original_packet{ };

	bool format_spawn_schedule( const spawn_schedule_t& schedule, char* buffer, std::size_t size ) noexcept {
		const int written = std::snprintf( buffer, size, "schedule %d %d", schedule.m_first_command, schedule.m_start_tick );
		return written > 0 && static_cast< std::size_t >( written ) < size;
	}

	// ---- the host ------------------------------------------------------------------

	spawn_simulate_t paced_simulate( std::int32_t due, std::int32_t waiting ) noexcept {
		const std::int32_t run = due < waiting ? due : waiting;
		if( run == waiting )
			return { };
		if( run <= 0 )
			return { true, 0 };

		// PhysicsSimulate runs the oldest and keeps the newest
		// simTicksThisFrame - 1 for the next tick.
		return { false, waiting - run + 1 };
	}

	void SpawnPacer::reset( ) noexcept {
		const bool followed = m_stop || pacing( );
		*this               = SpawnPacer{ };
		m_stop              = followed;
	}

	void SpawnPacer::stop( ) noexcept {
		if( m_phase == phase_t::none )
			return;
		m_phase = phase_t::none;
		m_stop  = true;
	}

	bool SpawnPacer::tick( std::int32_t tick, std::uint8_t life_state, std::int32_t& next_think ) noexcept {
		if( life_state == life_alive ) {
			m_held_think = 0;
			return false;
		}

		// dead: the think that respawns the partner waits for the server's
		// clock instead of the partner's.
		m_drop_tick_base = 0;
		if( next_think > 0 )
			m_held_think = next_think;
		next_think = -1;

		const std::int32_t due = tick + spawn_lead_ticks;
		if( !m_held_think || m_held_think > due )
			return false;

		m_held_think   = 0;
		m_think_tick   = due;
		m_respawn_tick = tick;
		return true;
	}

	void SpawnPacer::thought( std::uint8_t life_state, std::int32_t& next_think ) noexcept {
		if( life_state == life_alive ) {
			// the drop's commands run on consecutive ticks from the respawn's.
			m_drop_tick_base = m_think_tick;
			return;
		}

		if( next_think > 0 ) {
			m_held_think = next_think;
			next_think   = -1;
		}
	}

	bool SpawnPacer::announce( std::int32_t tick, std::uint8_t life_state ) noexcept {
		if( m_phase == phase_t::hold && tick >= m_schedule.m_start_tick ) {
			// the respawn the schedule was for didn't come: let go.
			if( life_state == life_alive )
				m_phase = phase_t::run;
			else
				stop( );
		}
		if( m_phase == phase_t::run && tick >= m_schedule.m_start_tick + spawn_pace_ticks )
			m_phase = phase_t::none;

		// the held think will respawn the partner: the drop's schedule goes
		// out, and every command the partner hasn't run yet waits for it.
		if( m_phase != phase_t::none || !m_held_think || life_state != life_respawnable || m_last_command <= 0 )
			return false;

		const std::int32_t start = m_held_think - spawn_lead_ticks;
		if( start - tick < spawn_announce_ticks )
			return false;

		m_schedule = { m_last_command + 1, start };
		return true;
	}

	void SpawnPacer::sent( bool sent ) noexcept {
		if( !sent )
			return;
		m_phase = phase_t::hold;
		m_paced = 0;
	}

	spawn_simulate_t SpawnPacer::simulate( std::int32_t tick, std::int32_t waiting, bool simulating ) noexcept {
		if( m_phase == phase_t::none )
			return { };

		// paused, the game runs commands as they come; so does the partner.
		if( !simulating ) {
			stop( );
			return { };
		}

		const std::int32_t due = m_phase == phase_t::hold ? 0 : tick - m_schedule.m_start_tick + 1 - m_paced;
		return paced_simulate( due, waiting );
	}

	bool SpawnPacer::command( bool simulating, std::int32_t& tick_base, bool& game_paused ) const noexcept {
		if( !m_drop_tick_base )
			return true;

		// paused, the game runs each packet's commands as it comes, with no
		// time: they'd take ticks of the drop without moving the partner.
		if( !simulating )
			return false;

		tick_base = m_drop_tick_base;
		// set by commands that came while paused, it runs this one with no time.
		game_paused = false;
		return true;
	}

	bool SpawnPacer::ran( std::int32_t tick, std::int32_t command_number, bool grounded, std::int32_t tick_base ) noexcept {
		m_last_command = command_number;
		if( m_phase == phase_t::run )
			++m_paced;
		if( !m_drop_tick_base )
			return false;

		// the drop's clock carries on from the command that ran, until the
		// partner lands.
		if( !grounded ) {
			m_drop_tick_base = tick_base;
			return false;
		}
		m_drop_tick_base = 0;
		m_drop_ticks     = tick - m_respawn_tick + 1;
		return true;
	}

	bool SpawnPacer::take_stop( ) noexcept {
		const bool stop = m_stop;
		m_stop          = false;
		return stop;
	}

	// ---- the hold ------------------------------------------------------------------

	spawn_hold_step_t spawn_hold_step( bool waiting, float latency, bool paused, bool holding, std::int32_t noticed, float seconds ) noexcept {
		if( holding ) {
			if( !paused )
				return spawn_hold_step_t::release;
			return !waiting || seconds >= spawn_hold_seconds ? spawn_hold_step_t::resume : spawn_hold_step_t::none;
		}

		if( noticed >= 0 ) {
			if( !waiting || paused )
				return spawn_hold_step_t::release;
			return noticed >= spawn_hold_notice_frames ? spawn_hold_step_t::hold : spawn_hold_step_t::none;
		}

		return waiting && !paused && latency > spawn_hold_latency ? spawn_hold_step_t::notice : spawn_hold_step_t::none;
	}

	// ---- orange's client -----------------------------------------------------------

	std::int32_t scheduled_command( const spawn_schedule_t& schedule, std::int32_t server_tick ) noexcept {
		const std::int32_t paced = server_tick < schedule.m_start_tick ? 0 : server_tick - schedule.m_start_tick + 1;
		return schedule.m_first_command - 1 + paced;
	}

	bool schedule_over( const spawn_schedule_t& schedule, std::int32_t server_tick ) noexcept {
		return server_tick >= schedule.m_start_tick + spawn_pace_ticks;
	}

	bool correct_acknowledged( const spawn_schedule_t& schedule, std::int32_t server_tick, std::int32_t last_ack, std::int32_t& ack ) noexcept {
		if( schedule_over( schedule, server_tick ) )
			return false;

		// commands that came late run as soon as they come: the host has
		// run them all, and the acknowledgement is right.
		std::int32_t ran = scheduled_command( schedule, server_tick );
		if( ran >= ack )
			return false;
		if( ran < last_ack )
			ran = last_ack;
		if( ran == ack )
			return false;

		ack = ran;
		return true;
	}

	// ---- the hooks -----------------------------------------------------------------

	CoopSpawn::~CoopSpawn( ) {
		remove( );
	}

	bool CoopSpawn::install( const portal2_modules_t& modules, const Portal2Interfaces& interfaces, ConsoleCommandRegistry& commands ) {
		const game::fixes_signatures_t*  game   = game::fixes( );
		const game::engine_signatures_t* entity = game::active( ) ? game::active( )->engine : nullptr;
		if( m_instance || installed( ) || !modules.m_server || !modules.m_engine || !modules.m_client || !game || !game->portal_player_constructor ||
		    !game->client_state_acks || !entity || !entity->server_unknown_get_base_entity_slot || !entity->player_life_state || !entity->entity_flags ||
		    !interfaces.engine_server( ) || !interfaces.engine_client( ) )
			return false;

		const Address               constructor = modules.m_server.find( game->portal_player_constructor );
		const Address               acks        = modules.m_engine.find( game->client_state_acks );
		auto**                      vtable      = constructor ? constructor.at< void** >( game->xref_portal_player_vtable ) : nullptr;
		const Address               client      = acks.call_target( );
		const sdk::InterfaceFactory server_factory{ modules.m_server };
		const sdk::InterfaceFactory client_factory{ modules.m_client };
		auto*                       player_info = server_factory ? server_factory.get< sdk::IPlayerInfoManager >( ) : nullptr;
		void*                       prediction  = client_factory ? client_factory.get( game::client_prediction_interface ) : nullptr;
		m_paused_image                          = commands.find_variable( paused_image_cvar );
		if( !vtable || !modules.m_server.contains( Address{ vtable } ) || !client || !modules.m_engine.contains( client ) || !player_info || !prediction || !m_paused_image )
			return false;

		m_globals = player_info->GetGlobalVars( );
		if( !m_globals )
			return false;

		m_engine_server    = interfaces.engine_server( );
		m_engine_client    = interfaces.engine_client( );
		m_client_state     = client.as< void* (*)( ) >( );
		m_base_entity_slot = entity->server_unknown_get_base_entity_slot;
		m_think_slot       = game->entity_think_slot;
		m_net_info_slot    = game->engine_server_net_info_slot;
		m_is_paused_slot   = game->engine_server_paused_slot;
		m_pause_slot       = game->engine_server_pause_slot;
		m_latency_slot     = game->net_channel_latency_slot;
		m_handler_slot     = game->net_channel_handler_slot;
		m_force_wait       = game->client_force_wait_tick;
		m_life_state       = entity->player_life_state;
		m_flags            = entity->entity_flags;
		m_next_think       = game->entity_next_think;
		m_tick_base        = game->player_tick_base;
		m_game_paused      = game->player_game_paused;
		m_contexts         = game->player_command_contexts;
		m_context_size     = game->command_context_size;
		m_context_commands = game->command_context_commands;
		m_context_count    = game->command_context_count;
		m_context_dropped  = game->command_context_dropped;
		m_command_ack      = acks.at< std::int32_t >( game->xref_client_state_command_ack );
		m_last_command_ack = acks.at< std::int32_t >( game->xref_client_state_last_command_ack );
		m_server_tick      = acks.at< std::int32_t >( game->xref_client_state_server_tick );
		if( m_command_ack <= 0 || m_last_command_ack <= 0 || m_server_tick <= 0 ) {
			remove( );
			return false;
		}

		m_instance = this;
		m_original_simulate.store( reinterpret_cast< simulate_fn_t >( vtable[ game->player_physics_simulate_slot ] ), std::memory_order_release );
		m_original_command.store( reinterpret_cast< command_fn_t >( vtable[ game->player_run_command_slot ] ), std::memory_order_release );
		m_original_packet.store( vfunc< packet_fn_t >( prediction, static_cast< std::ptrdiff_t >( game->prediction_packet_slot ) ), std::memory_order_release );
		if( !m_command.install( vtable + game->player_run_command_slot, reinterpret_cast< void* >( &PlayerRunCommand ) ) ||
		    !m_packet.install( vmt_slot( prediction, game->prediction_packet_slot ), reinterpret_cast< void* >( &PreEntityPacketReceived ) ) ||
		    !m_simulate.install( vtable + game->player_physics_simulate_slot, reinterpret_cast< void* >( &PhysicsSimulate ) ) ) {
			remove( );
			return false;
		}

		return true;
	}

	void CoopSpawn::remove( ) {
		if( m_instance == this ) {
			let_go( );
			if( m_holding )
				end_hold( false );
			set_paused_image( false );
		}

		m_simulate.remove( );
		m_command.remove( );
		m_packet.remove( );
		if( m_instance == this )
			m_instance = nullptr;
		m_globals       = nullptr;
		m_engine_server = nullptr;
		m_engine_client = nullptr;
		m_client_state  = nullptr;
		m_paused_image  = nullptr;
		m_follows       = false;
		m_following     = false;
		m_role          = coop_role_t::none;
	}

	void* CoopSpawn::partner( ) const noexcept {
		return m_follows && m_globals ? sdk::edict_entity( *m_globals, partner_index, m_base_entity_slot ) : nullptr;
	}

	bool CoopSpawn::server_paused( ) const noexcept {
		return call_virtual< bool >( m_engine_server, m_is_paused_slot );
	}

	std::int32_t CoopSpawn::waiting_commands( const void* player ) const noexcept {
		// what PhysicsSimulate collects from the player's command contexts:
		// each context's commands, and the dropped packets it replays.
		const Address      vector{ Address{ player }.add( m_contexts ) };
		const Address      contexts = vector.at< Address >( );
		const std::int32_t count    = vector.at< std::int32_t >( 0x0c );
		std::int32_t       waiting{ };
		for( std::int32_t index = 0; contexts && index < count; ++index ) {
			const Address context = contexts.add( static_cast< std::ptrdiff_t >( index ) * m_context_size );
			if( !context.at< std::int32_t >( m_context_commands ) )
				continue;
			const std::int32_t dropped = context.at< std::int32_t >( m_context_dropped );
			waiting += context.at< std::int32_t >( m_context_count ) + ( dropped < 24 ? dropped : 0 );
		}
		return waiting;
	}

	void CoopSpawn::respawn( void* player, std::int32_t tick ) {
		// as the game's RunThink does, with the clock where the server's
		// tick plus the lead puts it.
		sdk::server_globals_t& globals = *m_globals;
		const float            time    = globals.m_cur_time;
		globals.m_cur_time             = static_cast< float >( m_pacer.think_tick( ) ) * globals.m_interval_per_tick;
		call_virtual< void >( player, m_think_slot );
		globals.m_cur_time = time;

		const Address entity{ player };
		const auto    life = entity.at< std::uint8_t >( m_life_state );
		m_pacer.thought( life, *entity.add( m_next_think ).as< std::int32_t* >( ) );
		if( life != life_alive )
			return;

		++m_respawns;
		// the game tests and the hand test read it.
		console_print( "[p2sr] coop_spawn_fix: orange respawned on server tick %d, its clock at %d\n", tick, m_pacer.think_tick( ) );
	}

	spawn_simulate_t CoopSpawn::simulate( void* player ) {
		if( !m_enabled.load( std::memory_order_relaxed ) || m_role != coop_role_t::host || player != partner( ) )
			return { };

		const std::int32_t tick       = m_globals->m_tick_count;
		const bool         simulating = !server_paused( );
		if( simulating && tick != m_last_tick ) {
			// once a server tick, before the partner's commands.
			m_last_tick = tick;
			const Address entity{ player };
			if( m_pacer.tick( tick, entity.at< std::uint8_t >( m_life_state ), *entity.add( m_next_think ).as< std::int32_t* >( ) ) )
				respawn( player, tick );

			if( m_pacer.announce( tick, entity.at< std::uint8_t >( m_life_state ) ) ) {
				char line[ 64 ];
				// the test has no remote client to tell; its pacing shows in the log.
				const bool sent = format_spawn_schedule( m_pacer.schedule( ), line, sizeof( line ) ) && ( send( line ) || m_test );
				m_pacer.sent( sent );
				if( sent )
					++m_schedules;
			}
		}

		const spawn_simulate_t step = m_pacer.simulate( tick, waiting_commands( player ), simulating );
		if( m_pacer.take_stop( ) )
			send( "stop" );
		return step;
	}

	void P2SR_THISCALL_HOOK CoopSpawn::PhysicsSimulate( void* player P2SR_EDX ) {
		const simulate_fn_t    original = m_original_simulate.load( std::memory_order_acquire );
		CoopSpawn*             self     = m_instance;
		const spawn_simulate_t step     = self ? self->simulate( player ) : spawn_simulate_t{ };
		if( step.m_hold || !original )
			return;
		if( !step.m_sim_ticks ) {
			original( player );
			return;
		}

		// the game keeps simTicksThisFrame - 1 of the newest commands for
		// the next tick.
		std::int32_t&      sim_ticks = self->m_globals->m_sim_ticks_this_frame;
		const std::int32_t saved     = sim_ticks;
		sim_ticks                    = step.m_sim_ticks;
		original( player );
		sim_ticks = saved;
	}

	void P2SR_THISCALL_HOOK CoopSpawn::PlayerRunCommand( void* player P2SR_EDX, void* command, void* move_helper ) {
		const command_fn_t original = m_original_command.load( std::memory_order_acquire );
		CoopSpawn*         self     = m_instance;
		if( !original )
			return;
		if( !self || !self->m_enabled.load( std::memory_order_relaxed ) || self->m_role != coop_role_t::host ) {
			original( player, command, move_helper );
			return;
		}

		// commands run while the game is held still would move both
		// players' clocks, and the challenge mode timer with them.
		const bool simulating = !self->server_paused( );
		if( self->m_holding && !simulating )
			return;
		if( player != self->partner( ) ) {
			original( player, command, move_helper );
			return;
		}

		const Address entity{ player };
		auto&         tick_base   = *entity.add( self->m_tick_base ).as< std::int32_t* >( );
		auto&         game_paused = *entity.add( self->m_game_paused ).as< bool* >( );
		if( !self->m_pacer.command( simulating, tick_base, game_paused ) )
			return;

		original( player, command, move_helper );
		const bool grounded = ( entity.at< std::uint32_t >( self->m_flags ) & sdk::entity_flag_on_ground ) != 0;
		if( self->m_pacer.ran( self->m_globals->m_tick_count, Address{ command }.at< std::int32_t >( sdk::user_command_number ), grounded, tick_base ) )
			console_print( "[p2sr] coop_spawn_fix: orange landed %d server ticks after its respawn\n", self->m_pacer.drop_ticks( ) );
	}

	void CoopSpawn::correct( int& acknowledged ) {
		if( !m_following || !m_client_state )
			return;
		const Address state{ m_client_state( ) };
		if( !state )
			return;

		const std::int32_t server_tick = state.at< std::int32_t >( m_server_tick );
		if( schedule_over( m_schedule, server_tick ) ) {
			m_following = false;
			return;
		}

		auto&              ack = *state.add( m_command_ack ).as< std::int32_t* >( );
		const std::int32_t was = ack;
		if( !correct_acknowledged( m_schedule, server_tick, state.at< std::int32_t >( m_last_command_ack ), ack ) )
			return;

		// the commands the host held aren't acknowledged: the prediction
		// runs them again from the snapshot.
		acknowledged -= was - ack;
		++m_corrections;
	}

	void P2SR_THISCALL_HOOK CoopSpawn::PreEntityPacketReceived( void* prediction P2SR_EDX, int acknowledged, int world_update, int ticks_elapsed ) {
		const packet_fn_t original = m_original_packet.load( std::memory_order_acquire );
		if( CoopSpawn* self = m_instance; self && self->m_enabled.load( std::memory_order_relaxed ) )
			self->correct( acknowledged );
		if( original )
			original( prediction, acknowledged, world_update, ticks_elapsed );
	}

	// ---- the session ---------------------------------------------------------------

	bool CoopSpawn::send( const char* message ) noexcept {
		return m_link.m_send && m_link.m_send( m_link.m_context, message );
	}

	void CoopSpawn::let_go( ) {
		// back on the partner's own clock.
		if( void* player = partner( ); player && m_pacer.held_think( ) )
			*Address{ player }.add( m_next_think ).as< std::int32_t* >( ) = m_pacer.held_think( );
		m_pacer.reset( );
		if( m_pacer.take_stop( ) )
			send( "stop" );
		m_last_tick = -1;
	}

	void CoopSpawn::frame( const game_state_t& state, float frame_time ) {
		if( !installed( ) )
			return;

		const bool        enabled = m_enabled.load( std::memory_order_relaxed );
		const coop_role_t role    = state.m_demo_playback ? coop_role_t::none : state.m_coop_role;
		const bool        remote  = role != coop_role_t::none && ( !state.m_splitscreen || m_test );
		if( role != m_role ) {
			let_go( );
			m_follows   = false;
			m_following = false;
			m_hold_done = false;
			m_role      = role;
		}

		// each client says whether it follows schedules; the host reads its
		// partner's. a change is sent once, so this costs nothing per frame.
		if( --m_read_frames <= 0 ) {
			m_read_frames = spawn_read_frames;
			if( m_link.m_post )
				m_link.m_post( m_link.m_context, enabled && remote ? "1" : "0" );

			bool follows{ };
			if( enabled && remote && role == coop_role_t::host ) {
				const char* value = m_test ? "1" : m_link.m_partner ? m_link.m_partner( m_link.m_context )
				                                                    : "";
				follows           = value && std::strcmp( value, "1" ) == 0;
			}
			if( m_follows && !follows )
				let_go( );
			m_follows = follows;
		}

		if( !enabled || role != coop_role_t::guest )
			m_following = false;
		if( role == coop_role_t::host && m_follows && !m_test )
			hold_frame( frame_time );
		else if( m_holding || m_noticed >= 0 )
			end_hold( m_holding );
		if( m_image_hidden && role != coop_role_t::host && role != coop_role_t::guest )
			set_paused_image( false );
	}

	void CoopSpawn::hold_frame( float frame_time ) {
		void* player = partner( );
		if( !player || m_hold_done )
			return;
		// the partner is in: its full update is behind it.
		if( Address{ player }.at< std::uint8_t >( m_life_state ) == life_alive && !m_holding && m_noticed < 0 ) {
			m_hold_done = true;
			return;
		}

		void* channel = call_virtual< void*, int >( m_engine_server, m_net_info_slot, partner_index );
		void* handler = channel ? call_virtual< void* >( channel, m_handler_slot ) : nullptr;
		if( !handler )
			return;

		const bool  waiting = Address{ handler }.at< std::int32_t >( m_force_wait ) > 0;
		const float latency = call_virtual< float, int >( channel, m_latency_slot, 0 );
		const bool  paused  = server_paused( );
		if( m_holding )
			m_hold_seconds += frame_time;
		switch( spawn_hold_step( waiting, latency, paused, m_holding, m_noticed, m_hold_seconds ) ) {
		case spawn_hold_step_t::notice:
			// orange's client hides its pause image before the pause comes.
			if( send( "hold 1" ) ) {
				set_paused_image( true );
				m_noticed = 0;
			}
			break;
		case spawn_hold_step_t::hold:
			call_virtual< void, bool, bool >( m_engine_server, m_pause_slot, true, true );
			m_holding      = true;
			m_hold_seconds = 0.0f;
			++m_holds;
			console_print( "[p2sr] coop_spawn_fix: holding the game for orange's full update (%.0f ms ping)\n", static_cast< double >( latency ) * 1000.0 );
			break;
		case spawn_hold_step_t::resume:
			end_hold( true );
			break;
		case spawn_hold_step_t::release:
			end_hold( false );
			break;
		case spawn_hold_step_t::none:
			if( m_noticed >= 0 && !m_holding )
				++m_noticed;
			break;
		}
	}

	void CoopSpawn::end_hold( bool unpause ) {
		if( unpause && m_engine_server )
			call_virtual< void, bool, bool >( m_engine_server, m_pause_slot, false, true );
		if( m_holding || m_noticed >= 0 ) {
			send( "hold 0" );
			m_hold_done = true;
		}
		m_holding = false;
		m_noticed = -1;
		set_paused_image( false );
	}

	void CoopSpawn::level_end( ) {
		// the level's entities go: nothing of theirs is written back.
		m_pacer.reset( );
		m_pacer.take_stop( );
		m_last_tick = -1;
		m_holding   = false;
		m_noticed   = -1;
		m_hold_done = false;
		m_following = false;
		set_paused_image( false );
	}

	void CoopSpawn::set_paused_image( bool hidden ) {
		if( hidden == m_image_hidden || !m_paused_image || !m_engine_client )
			return;

		char command[ 64 ];
		if( hidden ) {
			const int written = std::snprintf( m_image_value, sizeof( m_image_value ), "%s", m_paused_image->value_text( ) );
			if( written <= 0 || static_cast< std::size_t >( written ) >= sizeof( m_image_value ) || !format_cvar_command( paused_image_cvar, "0", command, sizeof( command ) ) )
				return;
		} else if( !format_cvar_command( paused_image_cvar, m_image_value, command, sizeof( command ) ) ) {
			return;
		}

		m_engine_client->ExecuteClientCmd( command );
		m_image_hidden = hidden;
	}

	bool CoopSpawn::receive( std::int32_t count, const char* const* arguments ) {
		if( !installed( ) || !m_enabled.load( std::memory_order_relaxed ) || m_role != coop_role_t::guest || count < 1 || !arguments || !arguments[ 0 ] )
			return false;

		const char* kind = arguments[ 0 ];
		if( std::strcmp( kind, "schedule" ) == 0 && count == 3 ) {
			spawn_schedule_t schedule{ };
			if( !parse_whole( arguments[ 1 ], schedule.m_first_command ) || !parse_whole( arguments[ 2 ], schedule.m_start_tick ) || schedule.m_first_command <= 0 )
				return false;
			m_schedule  = schedule;
			m_following = true;
			++m_schedules;
			return true;
		}
		if( std::strcmp( kind, "stop" ) == 0 && count == 1 ) {
			m_following = false;
			return true;
		}
		if( std::strcmp( kind, "hold" ) == 0 && count == 2 && ( std::strcmp( arguments[ 1 ], "1" ) == 0 || std::strcmp( arguments[ 1 ], "0" ) == 0 ) ) {
			const bool hold = arguments[ 1 ][ 0 ] == '1';
			set_paused_image( hold );
			if( hold )
				++m_holds;
			return true;
		}
		return false;
	}

	void CoopSpawn::describe( char* out, std::size_t size ) const {
		const char* role = m_role == coop_role_t::host    ? ( m_follows ? "hosting a partner that follows" : "hosting a partner that doesn't follow (stock)" )
		                   : m_role == coop_role_t::guest ? "orange"
		                                                  : "not in online coop";
		std::snprintf( out, size, "%s%s; %u respawns, %u schedules, %u holds, %u corrections, last drop %d ticks", role, m_test ? " (test)" : "", m_respawns, m_schedules,
		               m_holds, m_corrections, m_pacer.drop_ticks( ) );
	}

}

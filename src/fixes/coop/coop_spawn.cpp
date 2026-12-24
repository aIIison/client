#include "coop_spawn.h"

#include "console.h"
#include "engine_signatures.h"
#include "fixes_signatures.h"
#include "interface_factory.h"
#include "loading/load_screen_delays.h"
#include "text.h"
#include "vmt.h"

#include <cstdio>
#include <cstring>

// the coop spawn fix in the game: its hooks and the session. coop_spawn_pacing.cpp decides what they do.
namespace p2sr {

	namespace {
		// the host's partner, orange, is edict 2.
		constexpr std::int32_t partner_index{ 2 };
		constexpr const char*  paused_image_cvar{ "cl_showpausedimage" };

		// PhysicsSimulate replays the packets a context lost, but only when there are fewer than this.
		constexpr std::int32_t replay_limit{ 24 };
	}

	CoopSpawn*                              CoopSpawn::m_instance{ };
	std::atomic< CoopSpawn::simulate_fn_t > CoopSpawn::m_original_simulate{ };
	std::atomic< CoopSpawn::command_fn_t >  CoopSpawn::m_original_command{ };
	std::atomic< CoopSpawn::packet_fn_t >   CoopSpawn::m_original_packet{ };

	CoopSpawn::~CoopSpawn( ) {
		remove( );
	}

	bool CoopSpawn::install( const portal2_modules_t& modules, const Portal2Interfaces& interfaces,
	                         ConsoleCommandRegistry& commands ) {
		if( m_instance || installed( ) )
			return false;

		if( !modules.m_server || !modules.m_engine || !modules.m_client )
			return false;

		if( !interfaces.engine_server( ) || !interfaces.engine_client( ) )
			return false;

		const game::fixes_signatures_t* game = game::fixes( );
		if( !game || !game->portal_player_constructor || !game->client_state_acks )
			return false;

		// the server's player class, and the engine's function that returns the client state.
		const Address constructor = modules.m_server.find( game->portal_player_constructor );
		const Address acks        = modules.m_engine.find( game->client_state_acks );
		auto**        vtable = constructor ? constructor.operand< void** >( game->xref_portal_player_vtable ) : nullptr;
		const Address client = acks.call_target( );

		// the server's clock, the client's prediction and the pause image.
		const sdk::InterfaceFactory server_factory{ modules.m_server };
		const sdk::InterfaceFactory client_factory{ modules.m_client };
		auto* player_info = server_factory ? server_factory.get< sdk::IPlayerInfoManager >( ) : nullptr;
		void* prediction  = client_factory ? client_factory.get( game::client_prediction_interface ) : nullptr;
		m_paused_image    = commands.find_variable( paused_image_cvar );

		// is everything there?
		if( !vtable || !modules.m_server.contains( Address{ vtable } ) )
			return false;

		if( !client || !modules.m_engine.contains( client ) )
			return false;

		if( !player_info || !prediction || !m_paused_image )
			return false;

		// the server's clock is in its globals.
		m_globals = player_info->GetGlobalVars( );
		if( !m_globals )
			return false;

		// keep what the fix calls.
		m_engine_server = interfaces.engine_server( );
		m_engine_client = interfaces.engine_client( );
		m_client_state  = client.as< sdk::CClientState* (*)( ) >( );

		// the engine's own code has to agree on where the client state's fields are.
		const game::engine_signatures_t& engine = game::portal2_engine_signatures( );
		const auto command_ack                  = acks.operand< std::int32_t >( game->xref_client_state_command_ack );
		const auto last_command_ack = acks.operand< std::int32_t >( game->xref_client_state_last_command_ack );
		const auto server_tick      = acks.operand< std::int32_t >( game->xref_client_state_server_tick );

		if( command_ack != engine.client_state_command_ack ||
		    last_command_ack != engine.client_state_last_command_ack ||
		    server_tick != engine.client_state_server_tick ) {
			remove( );
			return false;
		}

		// the hooks find this object and the originals here, so these come first.
		m_instance = this;
		m_original_simulate.store( reinterpret_cast< simulate_fn_t >( vtable[ game->player_physics_simulate_slot ] ),
		                           std::memory_order_release );
		m_original_command.store( reinterpret_cast< command_fn_t >( vtable[ game->player_run_command_slot ] ),
		                          std::memory_order_release );
		m_original_packet.store(
		    vfunc< packet_fn_t >( prediction, static_cast< std::ptrdiff_t >( game->prediction_packet_slot ) ),
		    std::memory_order_release );

		// all three hooks or none.
		if( !m_command.install( vtable + game->player_run_command_slot,
		                        reinterpret_cast< void* >( &PlayerRunCommand ) ) ||
		    !m_packet.install( vmt_slot( prediction, game->prediction_packet_slot ),
		                       reinterpret_cast< void* >( &PreEntityPacketReceived ) ) ||
		    !m_simulate.install( vtable + game->player_physics_simulate_slot,
		                         reinterpret_cast< void* >( &PhysicsSimulate ) ) ) {
			remove( );
			return false;
		}

		return true;
	}

	void CoopSpawn::remove( ) {
		// let go of the partner and the pause while the game's side is still known.
		if( m_instance == this ) {
			let_go( );

			if( m_holding )
				end_hold( false );

			set_paused_image( false );
		}

		// then the hooks come out.
		m_simulate.remove( );
		m_command.remove( );
		m_packet.remove( );

		if( m_instance == this )
			m_instance = nullptr;

		// and nothing of the game or the session stays.
		m_globals       = nullptr;
		m_engine_server = nullptr;
		m_engine_client = nullptr;
		m_client_state  = nullptr;
		m_paused_image  = nullptr;
		m_follows       = false;
		m_following     = false;
		m_role          = coop_role_t::none;
	}

	sdk::CBasePlayer* CoopSpawn::partner( ) const noexcept {
		if( !m_follows || !m_globals )
			return nullptr;

		// the fix leaves a partner alone whose fields it can't read.
		sdk::CBasePlayer* const player = sdk::edict_player( *m_globals, partner_index );
		const auto&             fields = sdk::CBaseEntity::fields( );

		return fields.movement_known( ) && fields.m_nNextThinkTick.known( ) ? player : nullptr;
	}

	std::int32_t CoopSpawn::waiting_commands( sdk::CBasePlayer& player ) const noexcept {
		const CUtlVector< sdk::CCommandContext >& contexts = player.m_CommandContext( );
		std::int32_t                              waiting{ };

		// as PhysicsSimulate collects them: the commands of each context, and the lost packets it replays.
		for( std::int32_t index = 0; contexts.m_pMemory && index < contexts.m_Size; ++index ) {
			const sdk::CCommandContext& context = contexts.m_pMemory[ index ];

			// an empty context replays nothing either.
			if( !context.cmds.m_Size )
				continue;

			waiting += context.numcmds;

			if( context.dropped_packets < replay_limit )
				waiting += context.dropped_packets;
		}

		return waiting;
	}

	void CoopSpawn::respawn( sdk::CBasePlayer* player, std::int32_t tick ) {
		// what the game's RunThink does, but with the clock at the server's tick plus the lead.
		sdk::CGlobalVars& globals = *m_globals;
		const float       time    = globals.curtime;
		globals.curtime           = static_cast< float >( m_pacer.think_tick( ) ) * globals.interval_per_tick;
		player->Think( );
		globals.curtime = time;

		// did it bring the partner back?
		const std::uint8_t life = player->m_lifeState( );
		m_pacer.thought( life, player->m_nNextThinkTick( ) );

		if( life != life_alive )
			return;

		++m_respawns;

		// the tests read this line.
		console_detail( "[p2sr] coop_spawn_fix: orange respawned on server tick %d, its clock at %d\n", tick,
		                m_pacer.think_tick( ) );
	}

	spawn_simulate_t CoopSpawn::simulate( sdk::CBasePlayer* player ) {
		if( !m_enabled.load( std::memory_order_relaxed ) || m_role != coop_role_t::host || player != partner( ) )
			return { };

		// once a server tick, before the partner's commands.
		const std::int32_t tick       = m_globals->tickcount;
		const bool         simulating = !m_engine_server->IsPaused( );

		if( simulating && tick != m_last_tick ) {
			m_last_tick = tick;
			server_tick( player, tick );
		}

		// which of the waiting commands may run?
		const spawn_simulate_t step = m_pacer.simulate( tick, waiting_commands( *player ), simulating );

		if( m_pacer.take_stop( ) )
			send( "stop" );

		return step;
	}

	void CoopSpawn::server_tick( sdk::CBasePlayer* player, std::int32_t tick ) {
		if( m_pacer.tick( tick, player->m_lifeState( ), player->m_nNextThinkTick( ) ) )
			respawn( player, tick );

		if( m_pacer.announce( tick, player->m_lifeState( ) ) )
			send_schedule( );
	}

	void CoopSpawn::send_schedule( ) {
		char       line[ 64 ];
		const bool fits = format_spawn_schedule( m_pacer.schedule( ), line, sizeof( line ) );

		// the test has nobody to tell, and its pacing shows in the log.
		const bool sent = fits && ( send( line ) || m_test );
		m_pacer.sent( sent );

		if( sent )
			++m_schedules;
	}

	void P2SR_THISCALL_HOOK CoopSpawn::PhysicsSimulate( sdk::CBasePlayer* player P2SR_EDX ) {
		const simulate_fn_t original = m_original_simulate.load( std::memory_order_acquire );
		CoopSpawn*          self     = m_instance;

		const spawn_simulate_t step = self ? self->simulate( player ) : spawn_simulate_t{ };
		if( step.m_hold || !original )
			return;

		// all of them, as the game would.
		if( !step.m_sim_ticks ) {
			original( player );
			return;
		}

		// only the oldest: the game keeps the newest simTicksThisFrame - 1 for the next tick.
		std::int32_t&      sim_ticks = self->m_globals->simTicksThisFrame;
		const std::int32_t saved     = sim_ticks;
		sim_ticks                    = step.m_sim_ticks;

		original( player );
		sim_ticks = saved;
	}

	void P2SR_THISCALL_HOOK CoopSpawn::PlayerRunCommand( sdk::CBasePlayer* player P2SR_EDX, sdk::CUserCmd* command,
	                                                     void* move_helper ) {
		const command_fn_t original = m_original_command.load( std::memory_order_acquire );
		CoopSpawn*         self     = m_instance;

		if( !original )
			return;

		// only the host paces.
		if( !self || !self->m_enabled.load( std::memory_order_relaxed ) || self->m_role != coop_role_t::host ) {
			original( player, command, move_helper );
			return;
		}

		// commands that run while the game is held still would move both players' clocks, and the challenge
		// mode timer.
		const bool simulating = !self->m_engine_server->IsPaused( );
		if( self->m_holding && !simulating )
			return;

		if( player != self->partner( ) ) {
			original( player, command, move_helper );
			return;
		}

		// the partner's command: drop it, or run it on the drop's clock.
		std::int32_t& tick_base = player->m_nTickBase( );
		if( !self->m_pacer.command( simulating, tick_base, player->m_bGamePaused( ) ) )
			return;

		original( player, command, move_helper );

		// did it land the drop?
		const bool grounded = ( player->m_fFlags( ) & sdk::entity_flag_on_ground ) != 0;
		if( self->m_pacer.ran( self->m_globals->tickcount, command->command_number, grounded, tick_base ) )
			console_detail( "[p2sr] coop_spawn_fix: orange landed %d server ticks after its respawn\n",
			                self->m_pacer.drop_ticks( ) );
	}

	void CoopSpawn::correct( int& acknowledged ) {
		if( !m_following || !m_client_state )
			return;

		sdk::CClientState* state = m_client_state( );
		if( !state )
			return;

		// a schedule ends by itself.
		const std::int32_t server_tick = state->m_nServerTick( );
		if( schedule_over( m_schedule, server_tick ) ) {
			m_following = false;
			return;
		}

		// lower what the engine keeps to what the host ran.
		std::int32_t&      ack = state->command_ack( );
		const std::int32_t was = ack;

		if( !correct_acknowledged( m_schedule, server_tick, state->last_command_ack( ), ack ) )
			return;

		// the prediction then runs the commands the host held once more, from the snapshot.
		acknowledged -= was - ack;
		++m_corrections;
	}

	void P2SR_THISCALL_HOOK CoopSpawn::PreEntityPacketReceived( void* prediction P2SR_EDX, int acknowledged,
	                                                            int world_update, int ticks_elapsed ) {
		const packet_fn_t original = m_original_packet.load( std::memory_order_acquire );

		if( CoopSpawn* self = m_instance; self && self->m_enabled.load( std::memory_order_relaxed ) )
			self->correct( acknowledged );

		if( original )
			original( prediction, acknowledged, world_update, ticks_elapsed );
	}

	// -- the session --

	bool CoopSpawn::send( const char* message ) noexcept {
		return m_link.m_send && m_link.m_send( m_link.m_context, message );
	}

	void CoopSpawn::let_go( ) {
		// the think goes back on the partner's own clock.
		if( sdk::CBasePlayer* player = partner( ); player && m_pacer.held_think( ) )
			player->m_nNextThinkTick( ) = m_pacer.held_think( );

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

		// a new session, or the end of one.
		if( role != m_role ) {
			let_go( );
			m_follows   = false;
			m_following = false;
			m_hold_done = false;
			m_role      = role;
		}

		// who follows changes rarely, so this looks only now and then.
		if( --m_read_frames <= 0 ) {
			m_read_frames = spawn_read_frames;
			exchange_follows( enabled, remote );
		}

		if( !enabled || role != coop_role_t::guest )
			m_following = false;

		// the hold is the host's, and never outlives what it is for.
		if( role == coop_role_t::host && m_follows && !m_test )
			hold_frame( frame_time );
		else if( m_holding || m_noticed >= 0 )
			end_hold( m_holding );

		if( m_image_hidden && role != coop_role_t::host && role != coop_role_t::guest )
			set_paused_image( false );
	}

	void CoopSpawn::exchange_follows( bool enabled, bool remote ) {
		// the link sends a value only when it changes.
		const bool follow = enabled && remote;
		if( m_link.m_post )
			m_link.m_post( m_link.m_context, follow ? "1" : "0" );

		// the host: does the partner? in the test it always does.
		bool follows{ };

		if( follow && m_role == coop_role_t::host ) {
			const char* value = m_link.m_partner && !m_test ? m_link.m_partner( m_link.m_context ) : "";
			follows           = m_test || ( value && std::strcmp( value, "1" ) == 0 );
		}

		if( m_follows && !follows )
			let_go( );

		m_follows = follows;
	}

	void CoopSpawn::hold_frame( float frame_time ) {
		sdk::CBasePlayer* player = partner( );
		if( !player || m_hold_done )
			return;

		// the partner is in and has its full update already.
		if( player->m_lifeState( ) == life_alive && !m_holding && m_noticed < 0 ) {
			m_hold_done = true;
			return;
		}

		// what the server knows of the partner's connection.
		sdk::INetChannelInfo*   channel = m_engine_server->GetPlayerNetInfo( partner_index );
		const sdk::CBaseClient* handler = channel ? channel->GetMsgHandler( ) : nullptr;
		if( !handler )
			return;

		const bool  waiting = handler->m_nForceWaitForTick > 0;
		const float latency = channel->GetAvgLatency( sdk::INetChannelInfo::flow_outgoing );
		const bool  paused  = m_engine_server->IsPaused( );

		// one step of the hold.
		if( m_holding )
			m_hold_seconds += frame_time;

		switch( spawn_hold_step( waiting, latency, paused, m_holding, m_noticed, m_hold_seconds ) ) {
		case spawn_hold_step_t::notice:
			// orange hides its pause image before the pause comes.
			if( send( "hold 1" ) ) {
				set_paused_image( true );
				m_noticed = 0;
			}

			break;
		case spawn_hold_step_t::hold:
			// orange knows, so pause.
			m_engine_server->ServerPause( true, true );
			m_holding      = true;
			m_hold_seconds = 0.0f;
			++m_holds;
			console_detail( "[p2sr] coop_spawn_fix: holding the game for orange's full update (%.0f ms ping)\n",
			                static_cast< double >( latency ) * 1000.0 );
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
			m_engine_server->ServerPause( false, true );

		// orange was told of a hold, so it hears of the end too.
		if( m_holding || m_noticed >= 0 ) {
			send( "hold 0" );
			m_hold_done = true;
		}

		m_holding = false;
		m_noticed = -1;
		set_paused_image( false );
	}

	void CoopSpawn::level_end( ) {
		// the level's entities go, so nothing of theirs is put back.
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

		// hide it, and keep the player's own value.
		if( hidden ) {
			const int written = std::snprintf( m_image_value, sizeof( m_image_value ), "%s",
			                                   m_paused_image->GetString( ) );
			if( written <= 0 || static_cast< std::size_t >( written ) >= sizeof( m_image_value ) ||
			    !format_cvar_command( paused_image_cvar, "0", command, sizeof( command ) ) )
				return;
		}

		// or put that value back.
		if( !hidden && !format_cvar_command( paused_image_cvar, m_image_value, command, sizeof( command ) ) )
			return;

		m_engine_client->ExecuteClientCmd( command );
		m_image_hidden = hidden;
	}

	bool CoopSpawn::receive( std::int32_t count, const char* const* arguments ) {
		if( !installed( ) || !m_enabled.load( std::memory_order_relaxed ) || m_role != coop_role_t::guest )
			return false;

		if( count < 1 || !arguments || !arguments[ 0 ] )
			return false;

		// a drop's schedule: two whole numbers.
		const char* kind = arguments[ 0 ];
		if( std::strcmp( kind, "schedule" ) == 0 && count == 3 ) {
			spawn_schedule_t schedule{ };
			if( !parse_whole( arguments[ 1 ], schedule.m_first_command ) ||
			    !parse_whole( arguments[ 2 ], schedule.m_start_tick ) || schedule.m_first_command <= 0 )
				return false;

			m_schedule  = schedule;
			m_following = true;
			++m_schedules;

			return true;
		}

		// the host let go of it.
		if( std::strcmp( kind, "stop" ) == 0 && count == 1 ) {
			m_following = false;
			return true;
		}

		// a hold comes, or is over.
		if( std::strcmp( kind, "hold" ) != 0 || count != 2 )
			return false;

		const bool hold = std::strcmp( arguments[ 1 ], "1" ) == 0;
		if( !hold && std::strcmp( arguments[ 1 ], "0" ) != 0 )
			return false;

		set_paused_image( hold );

		if( hold )
			++m_holds;

		return true;
	}

	const char* CoopSpawn::role_text( ) const noexcept {
		if( m_role == coop_role_t::guest )
			return "orange";

		if( m_role != coop_role_t::host )
			return "not in online coop";

		return m_follows ? "hosting a partner that follows" : "hosting a partner that doesn't follow (stock)";
	}

	void CoopSpawn::describe( char* out, std::size_t size ) const {
		std::snprintf( out, size, "%s%s; %u respawns, %u schedules, %u holds, %u corrections, last drop %d ticks",
		               role_text( ), m_test ? " (test)" : "", m_respawns, m_schedules, m_holds, m_corrections,
		               m_pacer.drop_ticks( ) );
	}

}

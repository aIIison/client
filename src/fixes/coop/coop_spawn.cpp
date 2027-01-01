#include "coop_spawn.h"

#include "bridge/command_watch.h"
#include "client.h"
#include "console.h"
#include "engine/client_state.h"
#include "engine/net_channel.h"
#include "fixes.h"
#include "interface_factory.h"
#include "loading/load_screen_delays.h"
#include "report.h"
#include "run/run_mode.h"
#include "server/edict.h"
#include "server/entities.h"
#include "server/global_vars.h"
#include "server/portal_player.h"
#include "server/server_dll.h"
#include "server/user_command.h"
#include "text.h"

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

		// whether GetBaseLocalClient is there, and the engine's own code agrees on where the client state's fields are.
		bool find_client_state( ) {
			using state_t = sdk::CClientState;

			const found_signature_t code = sdk::GetBaseLocalClient.signature( ).find( );
			return sdk::engine( ).contains( code.m_address ) &&
			       code.mark( 1 ).value< std::uint32_t >( ) == offsetof( state_t, command_ack ) &&
			       code.mark( 2 ).value< std::uint32_t >( ) == offsetof( state_t, last_command_ack ) &&
			       code.mark( 3 ).value< std::uint32_t >( ) == offsetof( state_t, m_nServerTick );
		}
	}

	CoopSpawn* CoopSpawn::m_instance{ };

	CoopSpawn::CoopSpawn( )
	    : Feature{ "coop_spawn_fix",
	               "when hosting online coop with a partner whose client follows (P2SR), the partner respawns 6 ticks "
	               "before you and drops in exactly 71 ticks every attempt; above 200 ms ping the game holds still a "
	               "moment while the partner's demo starts, with no pause screen" } {
		goes_in( stage_t::first_frame );
		needs< Fixes >( );
	}

	CoopSpawn::~CoopSpawn( ) {
		remove( );
	}

	void CoopSpawn::install( ) {
		Fixes& fixes = get< Fixes >( );
		fixes.commands( ).add( "p2sr_coop_spawn_test",
		                       "Development: treat a split-screen partner as a remote one that follows coop_spawn_fix's "
		                       "schedules: p2sr_coop_spawn_test 0|1.",
		                       &test_command );

		if( !hook( fixes.modules( ), fixes.interfaces( ), fixes.commands( ) ) ) {
			fail( "the server's player, the engine's client state or the client's prediction wasn't found on this "
			      "build; coop plays as stock" );
			return;
		}

		listen< &CoopSpawn::on_frame >( );
		listen< &CoopSpawn::on_level_end >( );
	}

	bool CoopSpawn::hook( const portal2_modules_t& modules, const Portal2Interfaces& interfaces,
	                      ConsoleCommandRegistry& commands ) {
		if( !interfaces.engine_server( ) || !interfaces.engine_client( ) || !find_client_state( ) )
			return false;

		// the server's clock, the client's prediction and the pause image.
		const sdk::InterfaceFactory server_factory{ modules.m_server };
		const sdk::InterfaceFactory client_factory{ modules.m_client };
		auto* const                 player_info = server_factory.get< sdk::IPlayerInfoManager >( );
		auto* const                 prediction  = client_factory.get< sdk::IPrediction >( );
		sdk::ConVar* const          image       = commands.find_variable( paused_image_cvar );

		if( !player_info || !prediction || !image )
			return false;

		// the server's clock is in its globals.
		m_globals = player_info->GetGlobalVars( );
		if( !m_globals )
			return false;

		// keep what the fix calls.
		m_engine_server = interfaces.engine_server( );
		m_paused_image.use( interfaces.engine_client( ), image );

		// the hooks find this object here, so it comes first. all three or none.
		m_instance = this;

		return m_PlayerRunCommand.install< &PlayerRunCommand >( &sdk::CPortal_Player::vmt->PlayerRunCommand,
		                                                        modules.m_server ) &&
		       m_PreEntityPacketReceived.install< &PreEntityPacketReceived >( &prediction->PreEntityPacketReceived,
		                                                                      modules.m_client ) &&
		       m_PhysicsSimulate.install< &PhysicsSimulate >( &sdk::CPortal_Player::vmt->PhysicsSimulate,
		                                                      modules.m_server );
	}

	void CoopSpawn::remove( ) {
		// let go of the partner and the pause while the game's side is still known.
		if( m_instance == this ) {
			let_go( );

			if( m_holding )
				end_hold( false );

			m_paused_image.hide( false );
			m_paused_image.frame( );
		}

		// then the hooks come out.
		m_PhysicsSimulate.remove( );
		m_PlayerRunCommand.remove( );
		m_PreEntityPacketReceived.remove( );

		if( m_instance == this )
			m_instance = nullptr;

		// and nothing of the game or the session stays.
		m_paused_image.use( nullptr, nullptr );
		m_globals       = nullptr;
		m_engine_server = nullptr;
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
		const sdk::CUtlVector< sdk::CCommandContext >& contexts = player.m_CommandContext( );
		std::int32_t                                   waiting{ };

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

		if( life != sdk::LIFE_ALIVE )
			return;

		++m_respawns;

		// the tests read this line.
		console_detail( "[p2sr] coop_spawn_fix: orange respawned on server tick %d, its clock at %d\n", tick,
		                m_pacer.think_tick( ) );
	}

	spawn_simulate_t CoopSpawn::simulate( sdk::CBasePlayer* player ) {
		if( !on( ) || m_role != coop_role_t::host || player != partner( ) )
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

	void CoopSpawn::PhysicsSimulate( sdk::CBasePlayer* player ) {
		CoopSpawn*             self = m_instance;
		const spawn_simulate_t step = self ? self->simulate( player ) : spawn_simulate_t{ };
		if( step.m_hold )
			return;

		// all of them, as the game would.
		if( !step.m_sim_ticks ) {
			m_PhysicsSimulate.original( player );
			return;
		}

		// only the oldest: the game keeps the newest simTicksThisFrame - 1 for the next tick.
		std::int32_t&      sim_ticks = self->m_globals->simTicksThisFrame;
		const std::int32_t saved     = sim_ticks;
		sim_ticks                    = step.m_sim_ticks;

		m_PhysicsSimulate.original( player );
		sim_ticks = saved;
	}

	void CoopSpawn::PlayerRunCommand( sdk::CBasePlayer* player, sdk::CUserCmd* command, void* move_helper ) {
		// only the host paces.
		CoopSpawn* self = m_instance;
		if( !self || !self->on( ) || self->m_role != coop_role_t::host ) {
			m_PlayerRunCommand.original( player, command, move_helper );
			return;
		}

		// commands that run while the game is held still would move both players' clocks, and the challenge
		// mode timer.
		const bool simulating = !self->m_engine_server->IsPaused( );
		if( self->m_holding && !simulating )
			return;

		if( player != self->partner( ) ) {
			m_PlayerRunCommand.original( player, command, move_helper );
			return;
		}

		// the partner's command: drop it, or run it on the drop's clock.
		std::int32_t& tick_base = player->m_nTickBase( );
		if( !self->m_pacer.command( simulating, tick_base, player->m_bGamePaused( ) ) )
			return;

		m_PlayerRunCommand.original( player, command, move_helper );

		// did it land the drop?
		const bool grounded = ( player->m_fFlags( ) & sdk::FL_ONGROUND ) != 0;
		if( self->m_pacer.ran( self->m_globals->tickcount, command->command_number, grounded, tick_base ) )
			console_detail( "[p2sr] coop_spawn_fix: orange landed %d server ticks after its respawn\n",
			                self->m_pacer.drop_ticks( ) );
	}

	void CoopSpawn::correct( int& acknowledged ) {
		if( !m_following )
			return;

		sdk::CClientState* state = sdk::GetBaseLocalClient( );
		if( !state )
			return;

		// a schedule ends by itself.
		const std::int32_t server_tick = state->m_nServerTick;
		if( schedule_over( m_schedule, server_tick ) ) {
			m_following = false;
			return;
		}

		// lower what the engine keeps to what the host ran.
		std::int32_t&      ack = state->command_ack;
		const std::int32_t was = ack;

		if( !correct_acknowledged( m_schedule, server_tick, state->last_command_ack, ack ) )
			return;

		// the prediction then runs the commands the host held once more, from the snapshot.
		acknowledged -= was - ack;
		++m_corrections;
	}

	void CoopSpawn::PreEntityPacketReceived( sdk::IPrediction* prediction, int acknowledged, int world_update,
	                                         int ticks_elapsed ) {
		if( CoopSpawn* self = m_instance; self && self->on( ) )
			self->correct( acknowledged );

		m_PreEntityPacketReceived.original( prediction, acknowledged, world_update, ticks_elapsed );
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

	void CoopSpawn::on_frame( const frame_event_t& event ) {
		const game_state_t& state  = *event.m_state;
		const coop_role_t   role   = state.m_demo_playback ? coop_role_t::none : state.m_coop_role;
		const bool          remote = role != coop_role_t::none && ( !state.m_splitscreen || m_test );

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
			exchange_follows( on( ), remote );
		}

		if( !on( ) || role != coop_role_t::guest )
			m_following = false;

		// the hold is the host's, and never outlives what it is for.
		if( role == coop_role_t::host && m_follows && !m_test )
			hold_frame( event.m_frame_time );
		else if( m_holding || m_noticed >= 0.0f )
			end_hold( m_holding );

		// out of the session, or as a guest with the fix off, nobody says that the hold is over.
		if( role == coop_role_t::none || ( role == coop_role_t::guest && !on( ) ) )
			m_paused_image.hide( false );

		m_paused_image.frame( );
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
		if( player->m_lifeState( ) == sdk::LIFE_ALIVE && !m_holding && m_noticed < 0.0f ) {
			m_hold_done = true;
			return;
		}

		// what the server knows of the partner's connection.
		sdk::INetChannelInfo*   channel = m_engine_server->GetPlayerNetInfo( partner_index );
		const sdk::CBaseClient* handler = channel ? channel->GetMsgHandler( ) : nullptr;
		if( !handler )
			return;

		const bool  waiting = handler->m_nForceWaitForTick > 0;
		const float latency = channel->GetAvgLatency( sdk::INetChannelInfo::FLOW_OUTGOING );
		const bool  paused  = m_engine_server->IsPaused( );

		// one step of the hold.
		if( m_holding )
			m_hold_seconds += frame_time;
		else if( m_noticed >= 0.0f )
			m_noticed += frame_time;

		switch( spawn_hold_step( waiting, latency, paused, m_holding, m_noticed, m_hold_seconds ) ) {
		case spawn_hold_step_t::notice:
			// orange hides its pause image before the pause comes.
			if( send( "hold 1" ) ) {
				m_paused_image.hide( true );
				m_noticed = 0.0f;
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
			break;
		}
	}

	void CoopSpawn::end_hold( bool unpause ) {
		if( unpause && m_engine_server )
			m_engine_server->ServerPause( false, true );

		// orange was told of a hold, so it hears of the end too.
		if( m_holding || m_noticed >= 0.0f ) {
			send( "hold 0" );
			m_hold_done = true;
		}

		m_holding = false;
		m_noticed = -1.0f;
		m_paused_image.hide( false );
	}

	void CoopSpawn::on_level_end( const level_end_event_t& ) {
		// the level's entities go, so nothing of theirs is put back.
		m_pacer.reset( );
		m_pacer.take_stop( );
		m_last_tick = -1;
		m_holding   = false;
		m_noticed   = -1.0f;
		m_hold_done = false;
		m_following = false;
		m_paused_image.hide( false );
	}

	void PausedImage::use( sdk::IVEngineClient* engine, sdk::ConVar* variable ) noexcept {
		m_engine   = engine;
		m_variable = variable;
	}

	void PausedImage::frame( ) {
		if( m_hide == m_hidden || !m_engine || !m_variable )
			return;

		char command[ 64 ];

		// hide it, and keep the player's own value.
		if( m_hide ) {
			const int written = std::snprintf( m_own_value, sizeof( m_own_value ), "%s", m_variable->GetString( ) );
			if( written <= 0 || static_cast< std::size_t >( written ) >= sizeof( m_own_value ) ||
			    !format_cvar_command( paused_image_cvar, "0", command, sizeof( command ) ) )
				return;
		}

		// or put that value back.
		if( !m_hide && !format_cvar_command( paused_image_cvar, m_own_value, command, sizeof( command ) ) )
			return;

		CommandWatch::run_now( m_engine, command );
		m_hidden = m_hide;
	}

	bool CoopSpawn::receive( std::int32_t count, const char* const* arguments ) {
		if( !on( ) || m_role != coop_role_t::guest )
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

		m_paused_image.hide( hold );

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

	const char* CoopSpawn::idle_word( ) const noexcept {
		if( !on( ) )
			return state_word( );

		if( m_role == coop_role_t::none )
			return "inactive";

		return m_role == coop_role_t::host && !m_follows ? "stock_partner" : nullptr;
	}

	std::string CoopSpawn::detail( ) const {
		char text[ 160 ]{ };
		std::snprintf( text, sizeof( text ),
		               "%s%s; %u respawns, %u schedules, %u holds, %u corrections, last drop %d ticks", role_text( ),
		               m_test ? " (test)" : "", m_respawns, m_schedules, m_holds, m_corrections, m_pacer.drop_ticks( ) );

		return text;
	}

	void CoopSpawn::report( Report& report ) const {
		const char* const idle = idle_word( );
		const bool        host = m_role == coop_role_t::host;

		// the respawn and the drop, which the host times.
		const char* const timed  = m_test ? "split_screen_test" : "timed";
		const char* const timing = host ? timed : "unknown";

		report.state( "coop_spawn_timing", idle ? idle : timing );

		// the hold until orange has its full update. orange only hides its pause picture.
		const char* const over = m_hold_done ? "over" : "ready";
		const char* const hold = m_holding ? "holding" : over;

		report.state( "coop_demo_hold", idle ? idle : hold );
		report.value( "pause_picture_hidden", m_paused_image.hidden( ) );

		// orange's commands: the host paces them, and orange corrects what it predicts of them.
		const bool acts = host ? m_pacer.pacing( ) : m_following;

		report.state( "coop_command_pacing", idle ? idle : "ready" );
		report.value( "host_paces", host && acts );
		report.value( "guest_corrects", !host && acts );
	}

	void CoopSpawn::test_command( const sdk::CCommand& command ) {
		CoopSpawn& fix = g_client.get< CoopSpawn >( );

		// turning it on is refused in run mode. off works in every mode.
		bool on{ };
		if( parse_toggle( command, on ) && ( !on || g_client.get< run_mode::RunMode >( ).may_develop( "p2sr_coop_spawn_test" ) ) )
			fix.set_test( on );

		console_print( "[p2sr] coop_spawn_fix test %s (p2sr_coop_spawn_test 0|1)\n", fix.test( ) ? "on" : "off" );
	}

}

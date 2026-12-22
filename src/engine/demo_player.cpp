#include "demo_player.h"

#include "address.h"
#include "engine_signatures.h"
#include "interfaces/demo.h"
#include "interfaces/engine.h"
#include "vmt.h"

#include <vector>

namespace p2sr {

	DemoPlayer*                                  DemoPlayer::m_instance{ };
	std::atomic< DemoPlayer::read_command_fn_t > DemoPlayer::m_original{ };
	std::atomic_bool                             DemoPlayer::m_blocked{ };
	DemoPlayer::command_filter_fn_t              DemoPlayer::m_filter{ };
	void*                                        DemoPlayer::m_filter_context{ };
	std::atomic< DemoPlayer::stop_client_fn_t >  DemoPlayer::m_stop_original{ };
	std::atomic< std::uint32_t >                 DemoPlayer::m_ends{ };

	DemoPlayer::~DemoPlayer( ) {
		remove( );
	}

	bool DemoPlayer::install( const portal2_modules_t& modules, const game::engine_signatures_t& signatures,
	                          sdk::IVEngineClient* engine_client, const char*& problem ) {
		problem = nullptr;
		if( m_installed || m_instance )
			return false;
		if( !engine_client || !signatures.client_state_disconnect ||
		    !signatures.xref_client_state_disconnect_demo_player || !signatures.demo_player_is_skipping_slot ||
		    !signatures.demo_console_command ) {
			problem = "demo start: the demo player isn't known on this OS; single-player demos start as they are, not "
			          "aligned to their tick pairs, and demo commands aren't blocked";
			return false;
		}

		// the player's pointer, as the recorder's: the operand of
		// `mov ecx, [imm32]` in CClientState::Disconnect, checked against
		// the engine's RTTI as the recorder is.
		const Address disconnect = modules.m_engine.find( signatures.client_state_disconnect );
		const Address operand    = disconnect ? disconnect.add( signatures.xref_client_state_disconnect_demo_player )
		                                      : Address{ };
		const bool    loads      = operand && ( operand.operand< std::uint16_t >( -2 ) == 0x0d8b ||
                                        operand.operand< std::uint8_t >( -1 ) == 0xa1 );
		auto*         player     = loads ? operand.to< Address >( ).to< sdk::CDemoPlayer* >( ) : nullptr;
		void**        methods    = vmt_of( player );
		if( !methods || !modules.m_engine.contains( Address{ methods[ -1 ] } ) ) {
			problem = "demo start: the demo player wasn't found; single-player demos start as they are, not aligned to "
			          "their tick pairs, and demo commands aren't blocked";
			return false;
		}

		const Address site   = modules.m_engine.find( signatures.demo_console_command );
		const Address call   = site ? site.add( signatures.xref_demo_console_command ) : Address{ };
		const Address target = call ? call.call_target( ) : Address{ };
		if( !site || !modules.m_engine.contains( target ) ) {
			problem = "demo start: the demo player's console command read wasn't found; single-player demos start as "
			          "they are, not aligned to their tick pairs, and demo commands aren't blocked";
			return false;
		}

		const std::uint8_t*               bytes = call.as< const std::uint8_t* >( );
		const std::vector< std::uint8_t > expected( bytes, bytes + 5 );
		m_original.store( target.as< read_command_fn_t >( ), std::memory_order_release );
		m_blocked.store( false, std::memory_order_relaxed );
		m_instance = this;
		if( !m_read_command.install( call.as< void* >( ), expected,
		                             reinterpret_cast< void* >( &ReadConsoleCommand ) ) ) {
			m_instance = nullptr;
			problem    = "demo start: the demo player's console command read couldn't be patched; single-player demos "
			             "start as they are, not aligned to their tick pairs, and demo commands aren't blocked";
			return false;
		}

		m_engine_client = engine_client;
		m_player        = player;
		m_installed     = true;

		// a demo's own end: the call in the dem_stop case. the rest
		// works without it; a run's demo list then ends after its first demo.
		const Address stop_site   = signatures.demo_stop ? modules.m_engine.find( signatures.demo_stop ) : Address{ };
		const Address stop_call   = stop_site ? stop_site.add( signatures.xref_demo_stop ) : Address{ };
		const Address stop_target = stop_call ? stop_call.call_target( ) : Address{ };
		if( stop_site && modules.m_engine.contains( stop_target ) ) {
			const std::uint8_t* stop_bytes = stop_call.as< const std::uint8_t* >( );
			m_stop_original.store( stop_target.as< stop_client_fn_t >( ), std::memory_order_release );
			m_stop.install( stop_call.as< void* >( ), { stop_bytes, stop_bytes + 5 },
			                reinterpret_cast< void* >( &ReachedStop ) );
		}
		if( !m_stop.installed( ) )
			problem =
			    "demo player: a demo's own end isn't known on this OS; a run's demo list stops after its first demo";
		return true;
	}

	void DemoPlayer::remove( ) {
		m_stop.remove( );
		m_read_command.remove( );
		m_blocked.store( false, std::memory_order_relaxed );
		if( m_instance == this )
			m_instance = nullptr;
		m_engine_client = nullptr;
		m_player        = nullptr;
		m_installed     = false;
	}

	std::int32_t DemoPlayer::playback_tick( ) const {
		return m_engine_client ? m_engine_client->GetDemoPlaybackTick( ) : 0;
	}

	bool DemoPlayer::skipping( ) const {
		return m_player && m_player->IsSkipping( );
	}

	void* P2SR_CDECL DemoPlayer::ReachedStop( ) {
		m_ends.fetch_add( 1, std::memory_order_relaxed );
		return m_stop_original.load( std::memory_order_acquire )( );
	}

	const char* P2SR_THISCALL_HOOK DemoPlayer::ReadConsoleCommand( void* self P2SR_EDX ) {
		// the command is read either way, so the demo goes on past it.
		const char* command = m_original.load( std::memory_order_acquire )( self );
		if( !m_instance || !command )
			return command;
		if( m_blocked.load( std::memory_order_relaxed ) )
			return "";
		return m_filter ? m_filter( m_filter_context, command ) : command;
	}

}

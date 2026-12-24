#include "demo_player.h"

#include "address.h"
#include "engine_signatures.h"
#include "interfaces/demo.h"
#include "interfaces/engine.h"
#include "vmt.h"

#include <vector>

namespace p2sr {

	namespace {
		// a direct call in the engine and the function it calls; both null when it wasn't found.
		struct call_t {
			Address m_call;
			Address m_target;

			// the call's own five bytes, which a patch checks before it goes in.
			std::vector< std::uint8_t > bytes( ) const {
				const std::uint8_t* first = m_call.as< const std::uint8_t* >( );
				return { first, first + 5 };
			}
		};

		// the call offset bytes into what signature finds.
		call_t find_call( const Module& engine, const char* signature, std::ptrdiff_t offset ) {
			const Address site = signature ? engine.find( signature ) : Address{ };
			const Address call = site.add( offset );

			const Address target = call.call_target( );
			if( !site || !engine.contains( target ) )
				return { };

			return { call, target };
		}

		// the player's pointer is in CClientState::Disconnect, as the recorder's is: the operand of `mov ecx, [imm32]`
		// or `mov eax, [imm32]`. it is checked against the engine's RTTI, which is in front of the VMT. null when any
		// of that isn't there.
		sdk::CDemoPlayer* find_player( const Module& engine, const game::engine_signatures_t& signatures ) {
			const Address disconnect = engine.find( signatures.client_state_disconnect );
			const Address operand    = disconnect.add( signatures.xref_client_state_disconnect_demo_player );
			const bool    loads      = operand && ( operand.operand< std::uint16_t >( -2 ) == 0x0d8b ||
                                            operand.operand< std::uint8_t >( -1 ) == 0xa1 );
			if( !loads )
				return nullptr;

			auto*  player  = operand.to< Address >( ).to< sdk::CDemoPlayer* >( );
			void** methods = vmt_of( player );

			return methods && engine.contains( Address{ methods[ -1 ] } ) ? player : nullptr;
		}
	}

	DemoPlayer*                                  DemoPlayer::m_instance{ };
	std::atomic< DemoPlayer::read_command_fn_t > DemoPlayer::m_original{ };
	std::atomic_bool                             DemoPlayer::m_blocked{ };
	DemoPlayer::command_filter_fn_t              DemoPlayer::m_filter{ };
	void*                                        DemoPlayer::m_filter_context{ };
	std::atomic< DemoPlayer::stop_client_fn_t >  DemoPlayer::m_stop_original{ };
	std::atomic< std::uint32_t >                 DemoPlayer::m_ends{ };
	std::atomic< DemoPlayer::skip_to_tick_fn_t > DemoPlayer::m_skip_original{ };
	DemoPlayer::skip_fn_t                        DemoPlayer::m_skip_listener{ };
	void*                                        DemoPlayer::m_skip_context{ };

	DemoPlayer::~DemoPlayer( ) {
		remove( );
	}

	const char* DemoPlayer::patch_read_command( const Module& engine, const game::engine_signatures_t& signatures ) {
		const call_t read = find_call( engine, signatures.demo_console_command, signatures.xref_demo_console_command );
		if( !read.m_call )
			return "demo start: the demo player's console command read wasn't found; single-player demos start as "
			       "they are, not aligned to their tick pairs, and demo commands aren't blocked";

		// all the hook needs is there before the patch goes in.
		m_original.store( read.m_target.as< read_command_fn_t >( ), std::memory_order_release );
		m_blocked.store( false, std::memory_order_relaxed );
		m_instance = this;

		void* const replacement = reinterpret_cast< void* >( &ReadConsoleCommand );
		if( m_read_command.install( read.m_call.as< void* >( ), read.bytes( ), replacement ) )
			return nullptr;

		m_instance = nullptr;
		return "demo start: the demo player's console command read couldn't be patched; single-player demos start as "
		       "they are, not aligned to their tick pairs, and demo commands aren't blocked";
	}

	void DemoPlayer::patch_stop( const Module& engine, const game::engine_signatures_t& signatures ) {
		const call_t stop = find_call( engine, signatures.demo_stop, signatures.xref_demo_stop );
		if( !stop.m_call )
			return;

		m_stop_original.store( stop.m_target.as< stop_client_fn_t >( ), std::memory_order_release );
		m_stop.install( stop.m_call.as< void* >( ), stop.bytes( ), reinterpret_cast< void* >( &ReachedStop ) );
	}

	bool DemoPlayer::install( const portal2_modules_t& modules, const game::engine_signatures_t& signatures,
	                          sdk::IVEngineClient* engine_client, const char*& problem ) {
		problem = nullptr;

		if( m_installed || m_instance )
			return false;

		// is the demo player known on this OS?
		const bool player_known = signatures.client_state_disconnect &&
		                          signatures.xref_client_state_disconnect_demo_player;
		const bool calls_known = signatures.demo_player_is_skipping_slot && signatures.demo_player_skip_to_tick_slot &&
		                         signatures.demo_console_command;
		if( !engine_client || !player_known || !calls_known ) {
			problem = "demo start: the demo player isn't known on this OS; single-player demos start as they are, not "
			          "aligned to their tick pairs, and demo commands aren't blocked";

			return false;
		}

		sdk::CDemoPlayer* player = find_player( modules.m_engine, signatures );
		if( !player ) {
			problem = "demo start: the demo player wasn't found; single-player demos start as they are, not aligned to "
			          "their tick pairs, and demo commands aren't blocked";

			return false;
		}

		problem = patch_read_command( modules.m_engine, signatures );
		if( problem )
			return false;

		m_engine_client = engine_client;
		m_player        = player;
		m_installed     = true;

		// a demo's own end. the rest works without it; a run's demo list then ends after its first demo.
		patch_stop( modules.m_engine, signatures );

		if( !m_stop.installed( ) )
			problem =
			    "demo player: a demo's own end isn't known on this OS; a run's demo list stops after its first demo";

		// the original first: the game may call ours right away.
		void** const skip = m_player->SkipToTickSlot( );
		m_skip_original.store( reinterpret_cast< skip_to_tick_fn_t >( *skip ), std::memory_order_release );
		m_skip.install( skip, reinterpret_cast< void* >( &SkipToTick ) );

		return true;
	}

	void DemoPlayer::remove( ) {
		m_skip.remove( );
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

	void P2SR_THISCALL_HOOK DemoPlayer::SkipToTick( void* self P2SR_EDX, int tick, bool relative, bool pause ) {
		m_skip_original.load( std::memory_order_acquire )( self, tick, relative, pause );

		// not for a tick it refused.
		if( m_instance && m_skip_listener && m_instance->skipping( ) )
			m_skip_listener( m_skip_context );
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

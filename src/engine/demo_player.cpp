#include "demo_player.h"

#include "engine/client_state.h"
#include "engine/demo.h"
#include "engine/engine_client.h"
#include "game_modules.h"
#include "rtti.h"

namespace p2sr {

	DemoPlayer*                     DemoPlayer::m_instance{ };
	std::atomic_bool                DemoPlayer::m_blocked{ };
	DemoPlayer::command_filter_fn_t DemoPlayer::m_filter{ };
	void*                           DemoPlayer::m_filter_context{ };
	std::atomic< std::uint32_t >    DemoPlayer::m_ends{ };
	DemoPlayer::skip_fn_t           DemoPlayer::m_skip_listener{ };
	void*                           DemoPlayer::m_skip_context{ };

	DemoPlayer::~DemoPlayer( ) {
		remove( );
	}

	const char* DemoPlayer::hook_console_commands( ) {
		const marked_code_t call = sdk::CDemoPlayer::read_console_command_call.find( ).mark( 1 );
		if( !sdk::engine( ).contains( call.lead( ) ) )
			return "demo start: the demo player's console command read wasn't found; single-player demos start as "
			       "they are, not aligned to their tick pairs, and demo commands aren't blocked";

		// all the hook needs is there before it goes in.
		m_blocked.store( false, std::memory_order_relaxed );
		m_instance = this;

		if( m_ReadConsoleCommand.install_at_call< &ReadConsoleCommand >( call ) )
			return nullptr;

		m_instance = nullptr;
		return "demo start: the demo player's console command read couldn't be hooked; single-player demos start as "
		       "they are, not aligned to their tick pairs, and demo commands aren't blocked";
	}

	bool DemoPlayer::hook_end( ) {
		const marked_code_t call = sdk::CDemoPlayer::end_call.find( ).mark( 1 );
		return sdk::engine( ).contains( call.lead( ) ) &&
		       m_GetBaseLocalClient.install_at_call< &GetBaseLocalClient >( call );
	}

	bool DemoPlayer::install( sdk::IVEngineClient* engine_client, const char*& problem ) {
		problem = nullptr;

		if( m_installed || m_instance )
			return false;

		sdk::CDemoPlayer* const* const found  = &sdk::demoplayer;
		sdk::CDemoPlayer* const        player = found ? *found : nullptr;
		if( !engine_client || !rtti::made_by( sdk::engine( ), player ) ) {
			problem = "demo start: the demo player wasn't found; single-player demos start as they are, not aligned to "
			          "their tick pairs, and demo commands aren't blocked";

			return false;
		}

		problem = hook_console_commands( );
		if( problem )
			return false;

		m_engine_client = engine_client;
		m_player        = player;
		m_installed     = true;

		// a demo's own end. the rest works without it.
		if( !hook_end( ) )
			problem = "demo player: a demo's own end wasn't found; a run's demo list stops after its first demo";

		m_SkipToTick.install< &SkipToTick >( &player->SkipToTick, sdk::engine( ) );

		return true;
	}

	void DemoPlayer::remove( ) {
		m_SkipToTick.remove( );
		m_GetBaseLocalClient.remove( );
		m_ReadConsoleCommand.remove( );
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

	void DemoPlayer::SkipToTick( sdk::CDemoPlayer* player, int tick, bool relative, bool pause ) {
		m_SkipToTick.original( player, tick, relative, pause );

		// not for a tick it refused.
		if( m_instance && m_skip_listener && m_instance->skipping( ) )
			m_skip_listener( m_skip_context );
	}

	sdk::CClientState* DemoPlayer::GetBaseLocalClient( ) {
		m_ends.fetch_add( 1, std::memory_order_relaxed );
		return m_GetBaseLocalClient.original( );
	}

	const char* DemoPlayer::ReadConsoleCommand( sdk::CDemoFile* file ) {
		// the command is read either way, so the demo goes on past it.
		const char* command = m_ReadConsoleCommand.original( file );
		if( !m_instance || !command )
			return command;

		if( m_blocked.load( std::memory_order_relaxed ) )
			return "";

		return m_filter ? m_filter( m_filter_context, command ) : command;
	}

}

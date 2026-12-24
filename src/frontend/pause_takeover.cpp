#include "pause_takeover.h"

#include "abi.h"
#include "callback.h"
#include "console.h"
#include "frontend_interface.h"
#include "game_modules.h"

#include <cstdint>
#include <vector>

namespace p2sr {

	// RunFrame's delayed call passes the panel in eax, which no calling convention covers, so a thunk hands
	// it over (os/abi.h).
	P2SR_REGISTER_THUNK( DelayedActivationHook, p2sr_pause_delayed_activation_dispatch )

	extern "C" void P2SR_CDECL p2sr_pause_delayed_activation_dispatch( os::registers_t* registers ) {
		const auto panel = static_cast< std::uintptr_t >( registers->m_eax );
		PauseTakeover::OnGameUIActivated( reinterpret_cast< sdk::CBaseModPanel* >( panel ) );
	}

	PauseTakeover* PauseTakeover::m_instance{ };

	PauseTakeover::~PauseTakeover( ) {
		remove( );
	}

	bool PauseTakeover::install( const sources_t& sources ) {
		if( !sources.m_events || !sources.m_open )
			return false;

		remove( );

		m_sources  = sources;
		m_frames   = 0;
		m_instance = this;

		return m_sources.m_events->add_listener< frame_event_t >( member_callback< &PauseTakeover::on_frame >, this );
	}

	void PauseTakeover::remove( ) {
		if( m_sources.m_events )
			m_sources.m_events->remove_listeners( this );

		m_delayed.remove( );
		m_OnGameUIActivated.remove( );

		if( m_instance == this )
			m_instance = nullptr;

		m_sources     = { };
		m_engine_vgui = nullptr;
	}

	bool PauseTakeover::game_ui_visible( ) const noexcept {
		return m_engine_vgui && m_engine_vgui->IsGameUIVisible( );
	}

	void PauseTakeover::fail( const char* why ) {
		console_print( "[p2sr] pause_menu: %s\n", why );

		if( m_sources.m_failed )
			m_sources.m_failed( m_sources.m_context, why );
	}

	bool PauseTakeover::hook( ) {
		// the engine's object that says whether the game's UI is up.
		m_engine_vgui = frontend::find_interface< sdk::IEngineVGui >( sdk::engine( ) );
		if( !m_engine_vgui ) {
			fail( "the engine's VEngineVGui001 wasn't found; the stock pause menu stays" );
			return false;
		}

		const activated_t activated = &sdk::CBaseModPanel::OnGameUIActivated;
		if( !activated ) {
			fail( "CBaseModPanel::OnGameUIActivated wasn't found in the client module; the stock pause menu stays" );
			return false;
		}

		// this is the game thread, the only one that runs the function.
		if( !m_OnGameUIActivated.install< &OnGameUIActivated >( activated ) ) {
			fail( "CBaseModPanel::OnGameUIActivated couldn't be hooked; the stock pause menu stays" );
			return false;
		}

		// both or none.
		if( !hook_delayed( activated ) ) {
			m_OnGameUIActivated.remove( );
			return false;
		}

		console_detail( "[p2sr] pause_menu: Esc in a level opens the client's pause menu\n" );
		return true;
	}

	// Linux only: RunFrame's call for a delayed activation goes the same way as the detoured function.
	bool PauseTakeover::hook_delayed( const activated_t& activated ) {
		if( !sdk::CBaseModPanel::delayed_activation.ported( ) )
			return true;

		// where RunFrame makes that call, which has to go to the body that the detoured function jumps to.
		const marked_code_t call = sdk::CBaseModPanel::delayed_activation.find( ).mark( 1 );
		const Address       body = activated.mark( 1 ).lead( );
		if( !call.m_start || !body || call.lead( ) != body ) {
			fail( "CBaseModPanel::RunFrame's delayed activation wasn't found in the client module; the stock pause "
			      "menu stays" );

			return false;
		}

		// the call as it stands there.
		const auto*                       bytes = call.m_start.as< const std::uint8_t* >( );
		const std::vector< std::uint8_t > expected( bytes, bytes + call.m_size );

		if( !m_delayed.install( call.m_start.as< void* >( ), expected,
		                        reinterpret_cast< void* >( &DelayedActivationHook ) ) ) {
			fail( "CBaseModPanel::RunFrame's delayed activation couldn't be hooked; the stock pause menu stays" );
			return false;
		}

		return true;
	}

	// the pause the GameUI made stays, whichever menu opens. for a delayed activation the delay is 0 by
	// now, so the original opens the stock menu at once.
	void PauseTakeover::OnGameUIActivated( sdk::CBaseModPanel* panel ) {
		PauseTakeover* takeover = m_instance;
		if( takeover ) {
			// a client screen that holds the pause keeps both menus closed, with the row off too.
			const sources_t& sources = takeover->m_sources;
			if( sources.m_keep_closed && sources.m_keep_closed( sources.m_context ) )
				return;

			if( takeover->m_enabled.load( std::memory_order_relaxed ) && sources.m_open( sources.m_context ) )
				return;
		}

		m_OnGameUIActivated.original( panel );
	}

	void PauseTakeover::on_frame( const frame_event_t& ) {
		if( m_frames++ % frontend::find_interval_frames != 0 )
			return;

		if( !sdk::client( ) )
			return;

		// it is loaded: hook it, and stop looking.
		m_sources.m_events->remove_listener< frame_event_t >( member_callback< &PauseTakeover::on_frame >, this );
		hook( );
	}

}

#include "pause_takeover.h"

#include "callback.h"
#include "console.h"
#include "engine_signatures.h"
#include "frontend_interface.h"
#include "frontend_signatures.h"
#include "module.h"

#include <cstdint>
#include <vector>

namespace p2sr {

	// RunFrame's delayed call passes the panel in eax, which no calling convention covers, so a thunk hands
	// it over (os/abi.h).
	P2SR_REGISTER_THUNK( DelayedActivationHook, p2sr_pause_delayed_activation_dispatch )

	extern "C" void P2SR_CDECL p2sr_pause_delayed_activation_dispatch( os::registers_t* registers ) {
		PauseTakeover::activate( reinterpret_cast< void* >( static_cast< std::uintptr_t >( registers->m_eax ) ) );
	}

	PauseTakeover*                               PauseTakeover::m_instance{ };
	std::atomic< PauseTakeover::activated_fn_t > PauseTakeover::m_original{ };

	bool PauseTakeover::supported( ) noexcept {
		const game::frontend_signatures_t& names = game::portal2_frontend_signatures( );
		if( !names.base_mod_panel_on_game_ui_activated || !names.base_mod_panel_on_game_ui_activated_prologue )
			return false;

		return game::portal2_engine_signatures( ).engine_vgui_is_game_ui_visible_slot != 0;
	}

	PauseTakeover::~PauseTakeover( ) {
		remove( );
	}

	bool PauseTakeover::install( const sources_t& sources ) {
		if( !supported( ) || !sources.m_events || !sources.m_open )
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
		m_detour.remove( );
		m_original.store( nullptr, std::memory_order_release );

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
		const game::frontend_signatures_t& names  = game::portal2_frontend_signatures( );
		const game::engine_signatures_t&   engine = game::portal2_engine_signatures( );

		// the engine's object that says whether the game's UI is up.
		m_engine_vgui = frontend::find_interface< sdk::IEngineVGui >( engine.engine_module );
		if( !m_engine_vgui ) {
			fail( "the engine's VEngineVGui001 wasn't found; the stock pause menu stays" );
			return false;
		}

		const Module  client{ engine.client_module };
		const Address activated = client.find( names.base_mod_panel_on_game_ui_activated );
		if( !activated ) {
			fail( "CBaseModPanel::OnGameUIActivated wasn't found in the client module; the stock pause menu stays" );
			return false;
		}

		// this is the game thread, the only one that runs the function, so the original is in place before
		// the next call.
		if( !m_detour.install( activated.as< void* >( ), names.base_mod_panel_on_game_ui_activated_prologue,
		                       reinterpret_cast< void* >( &OnGameUIActivated ) ) ) {
			fail( "CBaseModPanel::OnGameUIActivated couldn't be hooked; the stock pause menu stays" );
			return false;
		}

		m_original.store( reinterpret_cast< activated_fn_t >( m_detour.trampoline( ) ), std::memory_order_release );

		// both or none.
		if( !hook_delayed( activated ) ) {
			m_original.store( nullptr, std::memory_order_release );
			m_detour.remove( );

			return false;
		}

		console_detail( "[p2sr] pause_menu: Esc in a level opens the client's pause menu\n" );
		return true;
	}

	// GCC only: RunFrame's call for a delayed activation goes the same way as the detoured function.
	// without a signature there is nothing to do.
	bool PauseTakeover::hook_delayed( const Address& activated ) {
		const game::frontend_signatures_t& names = game::portal2_frontend_signatures( );
		if( !names.base_mod_panel_delayed_activation )
			return true;

		// where RunFrame makes that call.
		const Module  client{ game::portal2_engine_signatures( ).client_module };
		const Address site = client.find( names.base_mod_panel_delayed_activation );
		const Address call = site ? site.add( names.xref_base_mod_panel_delayed_call ) : Address{ };

		// the call has to go to the body that the detoured function jumps to.
		const Address body = activated.add( names.base_mod_panel_body_jump ).jump_target( );
		if( !call || !body || call.call_target( ) != body ) {
			fail( "CBaseModPanel::RunFrame's delayed activation wasn't found in the client module; the stock pause "
			      "menu stays" );

			return false;
		}

		// the call is five bytes long.
		const auto*                       bytes = call.as< const std::uint8_t* >( );
		const std::vector< std::uint8_t > expected( bytes, bytes + 5 );

		if( !m_delayed.install( call.as< void* >( ), expected, reinterpret_cast< void* >( &DelayedActivationHook ) ) ) {
			fail( "CBaseModPanel::RunFrame's delayed activation couldn't be hooked; the stock pause menu stays" );
			return false;
		}

		return true;
	}

	// the pause the GameUI made stays, whichever menu opens. for a delayed activation the delay is 0 by
	// now, so the original opens the stock menu at once.
	void PauseTakeover::activate( void* self ) {
		PauseTakeover* takeover = m_instance;
		if( takeover ) {
			// a client screen that holds the pause keeps both menus closed, with the row off too.
			const sources_t& sources = takeover->m_sources;
			if( sources.m_keep_closed && sources.m_keep_closed( sources.m_context ) )
				return;

			if( takeover->m_enabled.load( std::memory_order_relaxed ) && sources.m_open( sources.m_context ) )
				return;
		}

		if( const activated_fn_t original = m_original.load( std::memory_order_acquire ) )
			original( self );
	}

	void PauseTakeover::on_frame( const frame_event_t& ) {
		if( m_frames++ % frontend::find_interval_frames != 0 )
			return;

		const Module client{ game::portal2_engine_signatures( ).client_module };
		if( !client )
			return;

		// it is loaded: hook it, and stop looking.
		m_sources.m_events->remove_listener< frame_event_t >( member_callback< &PauseTakeover::on_frame >, this );
		hook( );
	}

	void P2SR_THISCALL_HOOK PauseTakeover::OnGameUIActivated( void* self P2SR_EDX ) {
		activate( self );
	}

}

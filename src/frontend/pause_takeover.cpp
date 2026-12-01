#include "pause_takeover.h"

#include "console.h"
#include "engine_signatures.h"
#include "frontend_interface.h"
#include "frontend_signatures.h"
#include "module.h"
#include "vmt.h"

#include <cstdint>
#include <vector>

namespace p2sr {

	// RunFrame's call of the activation body passes the panel in eax, which
	// no calling convention covers; the thunk hands it over (os/abi.h).
	P2SR_REGISTER_THUNK( DelayedActivationHook, p2sr_pause_delayed_activation_dispatch )

	extern "C" void P2SR_CDECL p2sr_pause_delayed_activation_dispatch( os::registers_t* registers ) {
		PauseTakeover::activate( reinterpret_cast< void* >( static_cast< std::uintptr_t >( registers->m_eax ) ) );
	}

	PauseTakeover*                               PauseTakeover::m_instance{ };
	std::atomic< PauseTakeover::activated_fn_t > PauseTakeover::m_original{ };

	bool PauseTakeover::supported( ) noexcept {
		const game::frontend_signatures_t& names = game::portal2_frontend_signatures( );
		return names.base_mod_panel_on_game_ui_activated && names.base_mod_panel_on_game_ui_activated_prologue && names.engine_vgui_is_game_ui_visible_slot;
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
		return m_sources.m_events->add_listener< frame_event_t >( &on_frame, this );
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
		using visible_fn_t = bool( P2SR_THISCALL* )( void* self );
		if( !m_engine_vgui )
			return false;

		const std::size_t slot = game::portal2_frontend_signatures( ).engine_vgui_is_game_ui_visible_slot;
		return vfunc< visible_fn_t >( m_engine_vgui, static_cast< std::ptrdiff_t >( slot ) )( m_engine_vgui );
	}

	void PauseTakeover::fail( const char* why ) {
		console_print( "[p2sr] pause_menu: %s\n", why );
		if( m_sources.m_failed )
			m_sources.m_failed( m_sources.m_context, why );
	}

	bool PauseTakeover::hook( ) {
		const game::frontend_signatures_t& names  = game::portal2_frontend_signatures( );
		const game::engine_signatures_t&   engine = game::portal2_engine_signatures( );
		m_engine_vgui                             = frontend::create_interface( engine.engine_module, frontend::engine_vgui_interface );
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

		// the game thread is the only one that runs the function, and it is
		// this one, so the original is in place before the next call.
		if( !m_detour.install( activated.as< void* >( ), names.base_mod_panel_on_game_ui_activated_prologue, reinterpret_cast< void* >( &OnGameUIActivated ) ) ) {
			fail( "CBaseModPanel::OnGameUIActivated couldn't be hooked; the stock pause menu stays" );
			return false;
		}

		m_original.store( reinterpret_cast< activated_fn_t >( m_detour.trampoline( ) ), std::memory_order_release );
		if( !hook_delayed( activated ) ) {
			m_original.store( nullptr, std::memory_order_release );
			m_detour.remove( );
			return false;
		}

		console_print( "[p2sr] pause_menu: Esc in a level opens the client's pause menu\n" );
		return true;
	}

	// GCC: RunFrame calls the activation body for a delayed activation; that
	// call goes through the same decision as the detoured function (#273).
	// nothing to do where the signature is null.
	bool PauseTakeover::hook_delayed( const Address& activated ) {
		const game::frontend_signatures_t& names = game::portal2_frontend_signatures( );
		if( !names.base_mod_panel_delayed_activation )
			return true;

		const Module  client{ game::portal2_engine_signatures( ).client_module };
		const Address site = client.find( names.base_mod_panel_delayed_activation );
		const Address call = site ? site.add( names.xref_base_mod_panel_delayed_call ) : Address{ };
		const Address jump = activated.add( names.base_mod_panel_body_jump );
		const Address body = jump.at< std::uint8_t >( ) == 0xe9 ? jump.rel32( 1 ) : Address{ };
		if( !call || !body || call.call_target( ) != body ) {
			fail( "CBaseModPanel::RunFrame's delayed activation wasn't found in the client module; the stock pause menu stays" );
			return false;
		}

		const auto*                       bytes = call.as< const std::uint8_t* >( );
		const std::vector< std::uint8_t > expected( bytes, bytes + 5 );
		if( !m_delayed.install( call.as< void* >( ), expected, reinterpret_cast< void* >( &DelayedActivationHook ) ) ) {
			fail( "CBaseModPanel::RunFrame's delayed activation couldn't be hooked; the stock pause menu stays" );
			return false;
		}

		return true;
	}

	// the stock menu opens only when the client's doesn't: the pause the
	// GameUI already started stays as it is either way. for a delayed
	// activation the delay is 0, so the original runs the body at once.
	// while a client screen holds the pause itself, neither opens, whatever
	// the pause_menu row says.
	void PauseTakeover::activate( void* self ) {
		PauseTakeover* takeover = m_instance;
		if( takeover ) {
			const sources_t& sources = takeover->m_sources;
			if( sources.m_keep_closed && sources.m_keep_closed( sources.m_context ) )
				return;
			if( takeover->m_enabled.load( std::memory_order_relaxed ) && sources.m_open( sources.m_context ) )
				return;
		}

		if( const activated_fn_t original = m_original.load( std::memory_order_acquire ) )
			original( self );
	}

	// until the client module is loaded, about once a second; then once.
	void PauseTakeover::on_frame( void* context, const frame_event_t& ) {
		auto* takeover = static_cast< PauseTakeover* >( context );
		if( takeover->m_frames++ % find_interval_frames != 0 )
			return;

		const Module client{ game::portal2_engine_signatures( ).client_module };
		if( !client )
			return;

		takeover->m_sources.m_events->remove_listener< frame_event_t >( &on_frame, context );
		takeover->hook( );
	}

	void P2SR_THISCALL_HOOK PauseTakeover::OnGameUIActivated( void* self P2SR_EDX ) {
		activate( self );
	}

}

#include "console_takeover.h"

#include "console.h"
#include "engine_signatures.h"
#include "frontend_interface.h"
#include "interfaces/engine.h"
#include "module.h"

namespace p2sr {

	ConsoleTakeover*                            ConsoleTakeover::m_instance{ };
	std::atomic< ConsoleTakeover::method_fn_t > ConsoleTakeover::m_original_show_console{ };
	std::atomic< ConsoleTakeover::method_fn_t > ConsoleTakeover::m_original_activate{ };
	std::atomic< ConsoleTakeover::method_fn_t > ConsoleTakeover::m_original_hide_console{ };
	std::atomic< ConsoleTakeover::query_fn_t >  ConsoleTakeover::m_original_is_console_visible{ };

	bool ConsoleTakeover::supported( ) noexcept {
		const game::engine_signatures_t& names = game::portal2_engine_signatures( );
		return names.engine_vgui_show_console_slot && names.game_console_activate_slot &&
		       names.game_console_hide_slot && names.game_console_is_visible_slot;
	}

	ConsoleTakeover::~ConsoleTakeover( ) {
		remove( );
	}

	bool ConsoleTakeover::install( const sources_t& sources ) {
		if( !supported( ) || !sources.m_events || !sources.m_open || ( m_instance && m_instance != this ) )
			return false;

		remove( );
		m_sources  = sources;
		m_frames   = 0;
		m_instance = this;
		return m_sources.m_events->add_listener< frame_event_t >( &on_frame, this );
	}

	void ConsoleTakeover::remove( ) {
		if( m_sources.m_events )
			m_sources.m_events->remove_listeners( this );
		m_is_console_visible.remove( );
		m_hide_console.remove( );
		m_activate.remove( );
		m_show_console.remove( );
		if( m_instance == this )
			m_instance = nullptr;
		m_sources     = { };
		m_engine_vgui = nullptr;
	}

	bool ConsoleTakeover::pause_game( ) {
		if( !m_engine_vgui || !game::portal2_engine_signatures( ).engine_vgui_activate_game_ui_slot || m_activating )
			return false;

		m_activating = true;
		m_engine_vgui->ActivateGameUI( );
		m_activating = false;
		return m_engine_vgui->IsGameUIVisible( );
	}

	bool ConsoleTakeover::resume_game( ) {
		if( !m_engine_vgui || !game::portal2_engine_signatures( ).engine_vgui_hide_game_ui_slot )
			return false;

		m_engine_vgui->HideGameUI( );
		return true;
	}

	void ConsoleTakeover::fail( const char* why ) {
		console_print( "[p2sr] console: %s\n", why );
		if( m_sources.m_failed )
			m_sources.m_failed( m_sources.m_context, why );
	}

	bool ConsoleTakeover::take( ) const {
		return m_enabled.load( std::memory_order_relaxed ) && m_sources.m_open &&
		       m_sources.m_open( m_sources.m_context );
	}

	bool ConsoleTakeover::holding( ) const {
		return m_sources.m_holding && m_sources.m_hide && m_sources.m_holding( m_sources.m_context );
	}

	// optional: without these slots toggleconsole leaves the client's console
	// open, as before #1062, and its own close still ends the pause.
	bool ConsoleTakeover::hook_close( sdk::IEngineVGui* engine_vgui ) {
		const game::engine_signatures_t& names = game::portal2_engine_signatures( );
		if( !names.engine_vgui_hide_console_slot || !names.engine_vgui_is_console_visible_slot )
			return false;

		void** hide    = engine_vgui->HideConsoleSlot( );
		void** visible = engine_vgui->IsConsoleVisibleSlot( );
		m_original_hide_console.store( reinterpret_cast< method_fn_t >( *hide ), std::memory_order_release );
		m_original_is_console_visible.store( reinterpret_cast< query_fn_t >( *visible ), std::memory_order_release );
		if( !m_hide_console.install( hide, reinterpret_cast< void* >( &HideConsole ) ) ||
		    !m_is_console_visible.install( visible, reinterpret_cast< void* >( &IsConsoleVisible ) ) ) {
			m_is_console_visible.remove( );
			m_hide_console.remove( );
			return false;
		}

		return true;
	}

	// VEngineVGui001 and GameConsole004 are one object each, with one vtable,
	// so each method has one slot to swap.
	bool ConsoleTakeover::hook( ) {
		const game::engine_signatures_t& names = game::portal2_engine_signatures( );
		auto* engine_vgui                      = frontend::find_interface< sdk::IEngineVGui >( names.engine_module );
		auto* panel                            = frontend::find_interface< sdk::IGameConsole >( names.client_module );
		if( !engine_vgui || !panel ) {
			fail( "the engine's VEngineVGui001 or the client's GameConsole004 wasn't found; the game's own console "
			      "stays" );
			return false;
		}

		// the originals are published before the slots change, so a hooked
		// call can never find them unset.
		void** show_console = engine_vgui->ShowConsoleSlot( );
		void** activate     = panel->ActivateSlot( );
		m_original_show_console.store( reinterpret_cast< method_fn_t >( *show_console ), std::memory_order_release );
		m_original_activate.store( reinterpret_cast< method_fn_t >( *activate ), std::memory_order_release );
		if( !m_show_console.install( show_console, reinterpret_cast< void* >( &ShowConsole ) ) ||
		    !m_activate.install( activate, reinterpret_cast< void* >( &Activate ) ) ) {
			m_activate.remove( );
			m_show_console.remove( );
			fail(
			    "IEngineVGui::ShowConsole or IGameConsole::Activate couldn't be hooked; the game's own console stays" );
			return false;
		}

		m_engine_vgui = engine_vgui;
		if( !hook_close( engine_vgui ) )
			console_print( "[p2sr] console: toggleconsole can't close the client's console on this build; its key and "
			               "Esc still do\n" );
		// -console showed the panel before the hooks went in: the client's
		// console takes its place.
		if( panel->IsConsoleVisible( ) && take( ) )
			panel->Hide( );

		console_detail( "[p2sr] console: the console key opens the client's console\n" );
		return true;
	}

	// until the client module is loaded, about once a second; then once.
	void ConsoleTakeover::on_frame( void* context, const frame_event_t& ) {
		auto* takeover = static_cast< ConsoleTakeover* >( context );
		if( takeover->m_frames++ % find_interval_frames != 0 )
			return;

		const Module client{ game::portal2_engine_signatures( ).client_module };
		if( !client )
			return;

		takeover->m_sources.m_events->remove_listener< frame_event_t >( &on_frame, context );
		takeover->hook( );
	}

	// taken, the client's console opens in the panel's place and, in a
	// level, pauses it through pause_game( ): the stock ShowConsole's own
	// ActivateGameUI, still inside this command, so at the stock timing.
	void P2SR_THISCALL_HOOK ConsoleTakeover::ShowConsole( void* self P2SR_EDX ) {
		const ConsoleTakeover* takeover = m_instance;
		if( takeover && takeover->take( ) )
			return;

		if( const method_fn_t original = m_original_show_console.load( std::memory_order_acquire ) )
			original( self );
	}

	void P2SR_THISCALL_HOOK ConsoleTakeover::Activate( void* self P2SR_EDX ) {
		const ConsoleTakeover* takeover = m_instance;
		if( takeover && takeover->take( ) )
			return;

		if( const method_fn_t original = m_original_activate.load( std::memory_order_acquire ) )
			original( self );
	}

	// toggleconsole's close: the client's console, while it holds the
	// pause it made, counts as the visible console, so the command runs
	// HideConsole( ) and then HideGameUI( ), the stock close.
	bool P2SR_THISCALL_HOOK ConsoleTakeover::IsConsoleVisible( void* self P2SR_EDX ) {
		const ConsoleTakeover* takeover = m_instance;
		if( takeover && takeover->holding( ) )
			return true;

		const query_fn_t original = m_original_is_console_visible.load( std::memory_order_acquire );
		return original && original( self );
	}

	void P2SR_THISCALL_HOOK ConsoleTakeover::HideConsole( void* self P2SR_EDX ) {
		const ConsoleTakeover* takeover = m_instance;
		if( takeover && takeover->holding( ) ) {
			takeover->m_sources.m_hide( takeover->m_sources.m_context );
			return;
		}

		if( const method_fn_t original = m_original_hide_console.load( std::memory_order_acquire ) )
			original( self );
	}

}

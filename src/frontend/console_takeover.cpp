#include "console_takeover.h"

#include "callback.h"
#include "console.h"
#include "frontend_interface.h"
#include "game_modules.h"

namespace p2sr {

	ConsoleTakeover* ConsoleTakeover::m_instance{ };

	ConsoleTakeover::~ConsoleTakeover( ) {
		remove( );
	}

	bool ConsoleTakeover::install( const sources_t& sources ) {
		if( m_instance && m_instance != this )
			return false;

		if( !sources.m_events || !sources.m_open )
			return false;

		remove( );

		m_sources  = sources;
		m_frames   = 0;
		m_instance = this;

		return m_sources.m_events->add_listener< frame_event_t >( member_callback< &ConsoleTakeover::on_frame >, this );
	}

	void ConsoleTakeover::remove( ) {
		if( m_sources.m_events )
			m_sources.m_events->remove_listeners( this );

		// the hooks come out in the reverse order.
		m_IsConsoleVisible.remove( );
		m_HideConsole.remove( );
		m_Activate.remove( );
		m_ShowConsole.remove( );

		if( m_instance == this )
			m_instance = nullptr;

		m_sources     = { };
		m_engine_vgui = nullptr;
	}

	bool ConsoleTakeover::pause_game( ) {
		if( !m_engine_vgui || m_activating )
			return false;

		m_activating = true;
		m_engine_vgui->ActivateGameUI( );
		m_activating = false;

		return m_engine_vgui->IsGameUIVisible( );
	}

	bool ConsoleTakeover::resume_game( ) {
		if( !m_engine_vgui )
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

	// without these hooks toggleconsole leaves the client's console open, but its own close still ends the
	// pause.
	bool ConsoleTakeover::hook_close( sdk::IEngineVGui* engine_vgui ) {
		if( m_HideConsole.install_on_top< &HideConsole >( &engine_vgui->HideConsole, sdk::engine( ) ) &&
		    m_IsConsoleVisible.install_on_top< &IsConsoleVisible >( &engine_vgui->IsConsoleVisible, sdk::engine( ) ) )
			return true;

		// both or none.
		m_IsConsoleVisible.remove( );
		m_HideConsole.remove( );

		return false;
	}

	bool ConsoleTakeover::hook( ) {
		auto* const engine_vgui = frontend::find_interface< sdk::IEngineVGui >( sdk::engine( ) );
		auto* const panel       = frontend::find_interface< sdk::IGameConsole >( sdk::client( ) );
		if( !engine_vgui || !panel ) {
			fail( "the engine's VEngineVGui001 or the client's GameConsole004 wasn't found; the game's own console "
			      "stays" );

			return false;
		}

		// both hooks or none.
		if( !m_ShowConsole.install_on_top< &ShowConsole >( &engine_vgui->ShowConsole, sdk::engine( ) ) ||
		    !m_Activate.install_on_top< &Activate >( &panel->Activate, sdk::client( ) ) ) {
			m_Activate.remove( );
			m_ShowConsole.remove( );
			fail(
			    "IEngineVGui::ShowConsole or IGameConsole::Activate couldn't be hooked; the game's own console stays" );

			return false;
		}

		// closing is optional.
		m_engine_vgui = engine_vgui;

		if( !hook_close( engine_vgui ) )
			console_print( "[p2sr] console: toggleconsole can't close the client's console on this build; its key and "
			               "Esc still do\n" );

		// with -console the panel is up already: the client's console takes its place.
		if( panel->IsConsoleVisible( ) && take( ) )
			panel->Hide( );

		console_detail( "[p2sr] console: the console key opens the client's console\n" );
		return true;
	}

	void ConsoleTakeover::on_frame( const frame_event_t& ) {
		if( m_frames++ % frontend::find_interval_frames != 0 )
			return;

		if( !sdk::client( ) )
			return;

		// it is loaded: hook it, and stop looking.
		m_sources.m_events->remove_listener< frame_event_t >( member_callback< &ConsoleTakeover::on_frame >, this );
		hook( );
	}

	// in a level the client's console then calls pause_game( ) itself, still inside this command, so the
	// pause comes when the stock one would.
	void ConsoleTakeover::ShowConsole( sdk::IEngineVGui* engine_vgui ) {
		const ConsoleTakeover* takeover = m_instance;
		if( !takeover || !takeover->take( ) )
			m_ShowConsole.original( engine_vgui );
	}

	void ConsoleTakeover::Activate( sdk::IGameConsole* panel ) {
		const ConsoleTakeover* takeover = m_instance;
		if( !takeover || !takeover->take( ) )
			m_Activate.original( panel );
	}

	// while the client's console holds its pause it counts as the visible one, so toggleconsole runs
	// HideConsole( ) and then HideGameUI( ), the stock close.
	bool ConsoleTakeover::IsConsoleVisible( sdk::IEngineVGui* engine_vgui ) {
		const ConsoleTakeover* takeover = m_instance;
		return ( takeover && takeover->holding( ) ) || m_IsConsoleVisible.original( engine_vgui );
	}

	void ConsoleTakeover::HideConsole( sdk::IEngineVGui* engine_vgui ) {
		const ConsoleTakeover* takeover = m_instance;
		if( takeover && takeover->holding( ) ) {
			takeover->m_sources.m_hide( takeover->m_sources.m_context );
			return;
		}

		m_HideConsole.original( engine_vgui );
	}

}

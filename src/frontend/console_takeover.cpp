#include "console_takeover.h"

#include "client.h"
#include "console.h"
#include "console/console.h"
#include "frontend_interface.h"
#include "game_modules.h"
#include "report.h"

#include <string>

namespace p2sr {

	ConsoleTakeover* ConsoleTakeover::m_instance{ };

	ConsoleTakeover::ConsoleTakeover( ) : SelfAdding{ "console_takeover", stage_t::menus } {
		needs< console::Console >( );
	}

	ConsoleTakeover::~ConsoleTakeover( ) {
		remove( );
	}

	void ConsoleTakeover::install( ) {
		m_frames   = 0;
		m_instance = this;

		listen< &ConsoleTakeover::on_frame >( );
	}

	void ConsoleTakeover::remove( ) {
		// the hooks come out in the reverse order.
		m_IsConsoleVisible.remove( );
		m_HideConsole.remove( );
		m_Activate.remove( );
		m_ShowConsole.remove( );

		if( m_instance == this )
			m_instance = nullptr;

		m_engine_vgui = nullptr;
	}

	void ConsoleTakeover::report( Report& report ) const {
		// the client's console pauses a level as the stock one does; without its hooks or its row the stock one opens.
		const auto& console = get< console::Console >( );
		const bool  ours    = hooked( ) && console.on( );

		report.state( "console_pause", ours ? "client" : "stock" );
		report.value( "open", console.showing( ) );
		report.value( "holds_pause", console.holding_pause( ) );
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

	// the client's console still opens with its key; only a scripted showconsole may show the game's panel.
	void ConsoleTakeover::hook_failed( const char* why ) {
		const std::string problem = std::string{ "console: " } + why;

		console_print( "[p2sr] %s\n", problem.c_str( ) );
		client( ).require( false, problem.c_str( ) );
	}

	bool ConsoleTakeover::take( ) const {
		auto& console = get< console::Console >( );
		return console.on( ) && console.open( );
	}

	bool ConsoleTakeover::holding( ) const {
		return get< console::Console >( ).holding_pause( );
	}

	// without these hooks toggleconsole leaves the client's console open, but its own close still ends the
	// pause.
	bool ConsoleTakeover::hook_close( sdk::IEngineVGui* engine_vgui ) {
		if( m_HideConsole.install< &HideConsole >( &engine_vgui->HideConsole, sdk::engine( ) ) &&
		    m_IsConsoleVisible.install< &IsConsoleVisible >( &engine_vgui->IsConsoleVisible, sdk::engine( ) ) )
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
			hook_failed( "the engine's VEngineVGui001 or the client's GameConsole004 wasn't found; the game's own console "
			             "stays" );

			return false;
		}

		// both hooks or none.
		if( !m_ShowConsole.install< &ShowConsole >( &engine_vgui->ShowConsole, sdk::engine( ) ) ||
		    !m_Activate.install< &Activate >( &panel->Activate, sdk::client( ) ) ) {
			m_Activate.remove( );
			m_ShowConsole.remove( );
			hook_failed(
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
		events( ).remove_listeners( this );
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
			takeover->get< console::Console >( ).close_for_game( );
			return;
		}

		m_HideConsole.original( engine_vgui );
	}

}

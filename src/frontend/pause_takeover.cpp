#include "pause_takeover.h"

#include "abi.h"
#include "challenge_mode/cm_finish_screen.h"
#include "client.h"
#include "console.h"
#include "console/console.h"
#include "console_takeover.h"
#include "frontend_interface.h"
#include "game_modules.h"
#include "load_hooks.h"
#include "loading/startup_film_client.h"
#include "menus/game_menu.h"
#include "menus/pause_screen.h"
#include "report.h"
#include "ui_backend.h"
#include "workshop/workshop_finish.h"

#include <cstdint>
#include <vector>

namespace p2sr {

	// RunFrame's delayed call passes the panel in eax, which no calling convention covers, so a thunk hands
	// it over (os/abi.h).
	__register_thunk( DelayedActivationHook, p2sr_pause_delayed_activation_dispatch )

	extern "C" void p2sr_pause_delayed_activation_dispatch( os::registers_t* registers ) {
		const auto panel = static_cast< std::uintptr_t >( registers->m_eax );
		PauseTakeover::OnGameUIActivated( reinterpret_cast< sdk::CBaseModPanel* >( panel ) );
	}

	PauseTakeover* PauseTakeover::m_instance{ };

	PauseTakeover::PauseTakeover( ) : SelfAdding{ "pause_takeover", stage_t::menus } {
		needs< pause::PauseScreen >( );
	}

	PauseTakeover::~PauseTakeover( ) {
		remove( );
	}

	void PauseTakeover::install( ) {
		m_frames   = 0;
		m_instance = this;

		listen< &PauseTakeover::on_frame >( );
	}

	void PauseTakeover::remove( ) {
		m_delayed.remove( );
		m_OnGameUIActivated.remove( );

		if( m_instance == this )
			m_instance = nullptr;

		m_engine_vgui       = nullptr;
		m_stock_menu_closed = false;
	}

	bool PauseTakeover::game_ui_visible( ) const noexcept {
		return m_engine_vgui && m_engine_vgui->IsGameUIVisible( );
	}

	// the row goes off with it: without the detour nothing opens the client's menu.
	void PauseTakeover::hook_failed( const char* why ) {
		console_print( "[p2sr] pause_menu: %s\n", why );
		client( ).feature_failed( pause::PauseScreen::which( ), why );
	}

	bool PauseTakeover::hook( ) {
		// the engine's object that says whether the game's UI is up.
		m_engine_vgui = frontend::find_interface< sdk::IEngineVGui >( sdk::engine( ) );
		if( !m_engine_vgui ) {
			hook_failed( "the engine's VEngineVGui001 wasn't found; the stock pause menu stays" );
			return false;
		}

		const auto activated = &sdk::CBaseModPanel::OnGameUIActivated;
		if( !activated ) {
			hook_failed( "CBaseModPanel::OnGameUIActivated wasn't found in the client module; the stock pause menu stays" );
			return false;
		}

		// this is the game thread, the only one that runs the function.
		if( !m_OnGameUIActivated.install< &OnGameUIActivated >( activated ) ) {
			hook_failed( "CBaseModPanel::OnGameUIActivated couldn't be hooked; the stock pause menu stays" );
			return false;
		}

		// both or none.
		if( !hook_delayed( ) ) {
			m_OnGameUIActivated.remove( );
			return false;
		}

		console_detail( "[p2sr] pause_menu: Esc in a level opens the client's pause menu\n" );
		return true;
	}

	// Linux only: RunFrame's call for a delayed activation goes the same way as the detoured function.
	bool PauseTakeover::hook_delayed( ) {
		if( !sdk::CBaseModPanel::delayed_activation.ported( ) )
			return true;

		// where RunFrame makes that call.
		const marked_code_t call = sdk::CBaseModPanel::delayed_activation.find( ).mark( 1 );
		if( !sdk::client( ).contains( call.lead( ) ) ) {
			hook_failed( "CBaseModPanel::RunFrame's delayed activation wasn't found in the client module; the stock pause "
			             "menu stays" );

			return false;
		}

		// the call as it stands there.
		const auto*                       bytes = call.m_start.as< const std::uint8_t* >( );
		const std::vector< std::uint8_t > expected( bytes, bytes + call.m_size );

		if( !m_delayed.install( call.m_start.as< void* >( ), expected,
		                        reinterpret_cast< void* >( &DelayedActivationHook ) ) ) {
			hook_failed( "CBaseModPanel::RunFrame's delayed activation couldn't be hooked; the stock pause menu stays" );
			return false;
		}

		return true;
	}

	// the pause the GameUI made stays, whichever menu opens. for a delayed activation the delay is 0 by
	// now, so the original opens the stock menu at once.
	void PauseTakeover::OnGameUIActivated( sdk::CBaseModPanel* panel ) {
		PauseTakeover* takeover = m_instance;
		if( takeover ) {
			takeover->m_stock_menu_closed = takeover->keeps_stock_menu_closed( );

			if( takeover->m_stock_menu_closed )
				return;
		}

		m_OnGameUIActivated.original( panel );
	}

	bool PauseTakeover::keeps_stock_menu_closed( ) {
		// a client screen that holds the pause keeps both menus closed, with the row off too.
		if( screen_holds_pause( ) )
			return true;

		return get< pause::PauseScreen >( ).on( ) && open_menu( );
	}

	void PauseTakeover::report( Report& report ) const {
		const pause::PauseScreen& menu = get< pause::PauseScreen >( );

		// what Esc opens now.
		const char* word = "stock";

		if( screen_holds_pause( ) )
			word = "suppressed";
		else if( hooked( ) && menu.on( ) )
			word = "client";

		report.state( "pause_menu", word );
		report.value( "open", menu.showing( ) );
		report.value( "game_ui", game_ui_visible( ) );
		report.value( "client_takes_input", UiBackend::instance( ).wants_input( ) );

		// the screens that pause a level by themselves.
		const bool film     = get< startup_film::StartupFilm >( ).holding( );
		const bool chamber  = get< cm::CmFinishScreen >( ).holding( );
		const bool workshop = get< workshop::FinishScreen >( ).holding( );

		report.state( "automatic_pause", film || chamber || workshop ? "holding" : "none" );
		report.value( "startup_film", film );
		report.value( "cm_results", chamber );
		report.value( "workshop_results", workshop );
	}

	// what paused the game the stock way stays the only thing over it.
	bool PauseTakeover::screen_holds_pause( ) const {
		if( get< ConsoleTakeover >( ).activating( ) || get< console::Console >( ).holding_pause( ) )
			return true;

		return get< menu::GameMenu >( ).panel_holds_pause( );
	}

	// the game paused and its UI is up: the client's menu opens, in a running map only.
	bool PauseTakeover::open_menu( ) {
		const game_state_t& state = client( ).game_state( );

		if( !state.m_map[ 0 ] || state.m_loading )
			return false;

		// a load brings up the game's UI before the state says it loads. true keeps the stock menu
		// closed; the client's stays closed too, under the loading screen.
		if( get< LoadHooks >( ).loading( ) )
			return true;

		return get< pause::PauseScreen >( ).open( );
	}

	void PauseTakeover::on_frame( const frame_event_t& ) {
		if( m_frames++ % frontend::find_interval_frames != 0 )
			return;

		if( !sdk::client( ) )
			return;

		// it is loaded: hook it, and stop looking.
		events( ).remove_listeners( this );
		hook( );
	}

}

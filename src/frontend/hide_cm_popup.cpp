#include "hide_cm_popup.h"

#include "bridge/engine_bridge.h"
#include "callback.h"
#include "client.h"
#include "console.h"
#include "frontend_interface.h"
#include "game_modules.h"
#include "text.h"

#include <cstdlib>
#include <string>

namespace p2sr {

	HideCmPopup* HideCmPopup::m_instance{ };

	HideCmPopup::HideCmPopup( )
	    : Feature{ "hide_cm_popup", "never show the game's own challenge mode stats and leaderboard popups; the score "
	                                "is still submitted" } {
		goes_in( stage_t::menus );
		frontend( );
	}

	HideCmPopup::~HideCmPopup( ) {
		remove( );
	}

	void HideCmPopup::install( ) {
		m_frames   = 0;
		m_instance = this;

		// it waits while it is off too, so that it can go on later.
		if( !events( ).add_listener< frame_event_t >( member_callback< &HideCmPopup::on_frame >, this ) )
			fail( "there is no room for its frame listener" );
	}

	void HideCmPopup::remove( ) {
		m_open.remove( );
		m_show.remove( );
		m_MsgFunc_ChallengeModeCheatSession.remove( );

		if( m_instance == this )
			m_instance = nullptr;
	}

	bool HideCmPopup::drops_open( const sdk::CCommand& command ) noexcept {
		if( equal_without_case( command.Arg( 0 ), "+leaderboard" ) )
			return true;

		if( !equal_without_case( command.Arg( 0 ), "leaderboard_open" ) || command.ArgC( ) <= 1 )
			return false;

		// the game reads the first argument as a number: 0 closes, anything else opens.
		return std::atoi( command.Arg( 1 ) ) != 0;
	}

	const char* HideCmPopup::hook_cheat_session( const function_address_t< cheat_session_t >& handler ) {
		if( !handler )
			return "the client's ChallengeModeCheatSession handler wasn't found; the stock cheated-run popup stays";

		// this is the game thread, the only one that runs the handler.
		if( !m_MsgFunc_ChallengeModeCheatSession.install< &MsgFunc_ChallengeModeCheatSession >( handler ) )
			return "the client's ChallengeModeCheatSession handler couldn't be hooked; the stock cheated-run popup stays";

		return nullptr;
	}

	const char* HideCmPopup::hook( sdk::ICvar* cvar ) {
		if( !cvar )
			return "the engine's VEngineCvar007 wasn't found; the stock challenge mode popups stay";

		if( m_open.install( cvar, "leaderboard_open", &leaderboard_open ) &&
		    m_show.install( cvar, "+leaderboard", &show_leaderboard ) )
			return nullptr;

		// both commands or none.
		m_open.remove( );
		m_show.remove( );

		return "leaderboard_open or +leaderboard isn't a console command of this game; the stock challenge mode popups "
		       "stay";
	}

	void HideCmPopup::on_frame( const frame_event_t& ) {
		if( m_frames++ % frontend::find_interval_frames != 0 )
			return;

		if( !sdk::client( ) )
			return;

		// it is loaded: put everything in, and stop looking.
		events( ).remove_listeners( this );

		// without the commands the row does nothing, so it goes off.
		if( const char* const why = hook( game( ).cvar( ) ) ) {
			console_print( "[p2sr] hide_cm_popup: %s\n", why );
			client( ).feature_failed( which( ), why );
		}

		// without the handler only the popup after a run with cheats stays.
		if( const char* const why = hook_cheat_session( &sdk::MsgFunc_ChallengeModeCheatSession ) ) {
			const std::string problem = std::string{ "hide_cm_popup: " } + why;

			console_print( "[p2sr] %s\n", problem.c_str( ) );
			client( ).require( false, problem.c_str( ) );
		}
	}

	// the message carries nothing, and the client's own panel says that the run had cheats on.
	void HideCmPopup::MsgFunc_ChallengeModeCheatSession( sdk::bf_read* message ) {
		HideCmPopup* hide = m_instance;
		if( hide && hide->on( ) ) {
			console_detail( "[p2sr] hide_cm_popup: kept the stock popup closed (ChallengeModeCheatSession)\n" );
			return;
		}

		m_MsgFunc_ChallengeModeCheatSession.original( message );
	}

	void HideCmPopup::run( const sdk::CCommand& command, const CommandWrap& wrap ) const {
		if( !on( ) || !drops_open( command ) ) {
			wrap.call_original( command );
			return;
		}

		// a couple of lines per chamber at most, which the game tests read.
		console_detail( "[p2sr] hide_cm_popup: kept the stock popup closed (%s %s)\n", command.Arg( 0 ),
		                command.Arg( 1 ) );
	}

	void HideCmPopup::leaderboard_open( const sdk::CCommand& command ) {
		if( const HideCmPopup* hide = m_instance )
			hide->run( command, hide->m_open );
	}

	void HideCmPopup::show_leaderboard( const sdk::CCommand& command ) {
		if( const HideCmPopup* hide = m_instance )
			hide->run( command, hide->m_show );
	}

}

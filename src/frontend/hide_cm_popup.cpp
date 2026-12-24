#include "hide_cm_popup.h"

#include "callback.h"
#include "console.h"
#include "frontend_interface.h"
#include "game_modules.h"
#include "text.h"

#include <cstdlib>

namespace p2sr {

	HideCmPopup* HideCmPopup::m_instance{ };

	HideCmPopup::~HideCmPopup( ) {
		remove( );
	}

	bool HideCmPopup::install( const sources_t& sources ) {
		if( !sources.m_events || !sources.m_cvar )
			return false;

		remove( );

		m_sources  = sources;
		m_frames   = 0;
		m_instance = this;

		return m_sources.m_events->add_listener< frame_event_t >( member_callback< &HideCmPopup::on_frame >, this );
	}

	void HideCmPopup::remove( ) {
		if( m_sources.m_events )
			m_sources.m_events->remove_listeners( this );

		m_open.remove( );
		m_show.remove( );
		m_MsgFunc_ChallengeModeCheatSession.remove( );

		if( m_instance == this )
			m_instance = nullptr;

		m_sources = { };
	}

	bool HideCmPopup::drops_open( const sdk::CCommand& command ) noexcept {
		if( equal_without_case( command.Arg( 0 ), "+leaderboard" ) )
			return true;

		if( !equal_without_case( command.Arg( 0 ), "leaderboard_open" ) || command.ArgC( ) <= 1 )
			return false;

		// the game reads the first argument as a number: 0 closes, anything else opens.
		return std::atoi( command.Arg( 1 ) ) != 0;
	}

	void HideCmPopup::fail( const char* why ) {
		console_print( "[p2sr] hide_cm_popup: %s\n", why );

		if( m_sources.m_failed )
			m_sources.m_failed( m_sources.m_context, why );
	}

	void HideCmPopup::problem( const char* why ) {
		console_print( "[p2sr] hide_cm_popup: %s\n", why );

		if( m_sources.m_problem )
			m_sources.m_problem( m_sources.m_context, why );
	}

	bool HideCmPopup::hook_cheat_session( const function_address_t< cheat_session_t >& handler ) {
		if( !handler ) {
			problem( "the client's ChallengeModeCheatSession handler wasn't found; the stock cheated-run popup stays" );
			return false;
		}

		// this is the game thread, the only one that runs the handler.
		if( !m_MsgFunc_ChallengeModeCheatSession.install< &MsgFunc_ChallengeModeCheatSession >( handler ) ) {
			problem( "the client's ChallengeModeCheatSession handler couldn't be hooked; the stock cheated-run popup "
			         "stays" );

			return false;
		}

		return true;
	}

	bool HideCmPopup::hook( sdk::ICvar* cvar ) {
		if( !cvar ) {
			fail( "the engine's VEngineCvar007 wasn't found; the stock challenge mode popups stay" );
			return false;
		}

		// both commands or none.
		if( !m_open.install( cvar, "leaderboard_open", &leaderboard_open ) ||
		    !m_show.install( cvar, "+leaderboard", &show_leaderboard ) ) {
			m_open.remove( );
			m_show.remove( );
			fail( "leaderboard_open or +leaderboard isn't a console command of this game; the stock challenge mode "
			      "popups stay" );

			return false;
		}

		return true;
	}

	void HideCmPopup::on_frame( const frame_event_t& ) {
		if( m_frames++ % frontend::find_interval_frames != 0 )
			return;

		if( !sdk::client( ) )
			return;

		// it is loaded: put everything in, and stop looking.
		m_sources.m_events->remove_listener< frame_event_t >( member_callback< &HideCmPopup::on_frame >, this );
		hook( m_sources.m_cvar( m_sources.m_context ) );
		hook_cheat_session( &sdk::MsgFunc_ChallengeModeCheatSession );
	}

	// the message carries nothing, and the client's own panel says that the run had cheats on.
	void HideCmPopup::MsgFunc_ChallengeModeCheatSession( sdk::bf_read* message ) {
		HideCmPopup* hide = m_instance;
		if( hide && hide->m_enabled.load( std::memory_order_relaxed ) ) {
			console_detail( "[p2sr] hide_cm_popup: kept the stock popup closed (ChallengeModeCheatSession)\n" );
			return;
		}

		m_MsgFunc_ChallengeModeCheatSession.original( message );
	}

	void HideCmPopup::run( const sdk::CCommand& command, const CommandWrap& wrap ) const {
		if( !m_enabled.load( std::memory_order_relaxed ) || !drops_open( command ) ) {
			wrap.call_original( command );
			return;
		}

		// a couple of lines per chamber at most, which the game tests read.
		console_detail( "[p2sr] hide_cm_popup: kept the stock popup closed (%s %s)\n", command.Arg( 0 ),
		                command.Arg( 1 ) );
	}

	void P2SR_CDECL HideCmPopup::leaderboard_open( const sdk::CCommand& command ) {
		if( const HideCmPopup* hide = m_instance )
			hide->run( command, hide->m_open );
	}

	void P2SR_CDECL HideCmPopup::show_leaderboard( const sdk::CCommand& command ) {
		if( const HideCmPopup* hide = m_instance )
			hide->run( command, hide->m_show );
	}

}

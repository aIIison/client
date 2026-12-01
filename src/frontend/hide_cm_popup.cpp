#include "hide_cm_popup.h"

#include "console.h"
#include "engine_signatures.h"
#include "module.h"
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
		return m_sources.m_events->add_listener< frame_event_t >( &on_frame, this );
	}

	void HideCmPopup::remove( ) {
		if( m_sources.m_events )
			m_sources.m_events->remove_listeners( this );
		m_open.remove( );
		m_show.remove( );
		if( m_instance == this )
			m_instance = nullptr;
		m_sources = { };
	}

	bool HideCmPopup::drops_open( const sdk::CCommand& command ) noexcept {
		if( equal_without_case( command.Arg( 0 ), "+leaderboard" ) )
			return true;
		// the game reads the first argument as a number: 0 closes, anything else opens.
		return equal_without_case( command.Arg( 0 ), "leaderboard_open" ) && command.ArgC( ) > 1 && std::atoi( command.Arg( 1 ) ) != 0;
	}

	// a line in the console and the log for each popup kept away: at most a
	// couple per chamber, and the game tests read it.
	void HideCmPopup::dropped( const sdk::CCommand& command ) {
		console_print( "[p2sr] hide_cm_popup: kept the stock popup closed (%s %s)\n", command.Arg( 0 ), command.Arg( 1 ) );
	}

	void HideCmPopup::fail( const char* why ) {
		console_print( "[p2sr] hide_cm_popup: %s\n", why );
		if( m_sources.m_failed )
			m_sources.m_failed( m_sources.m_context, why );
	}

	bool HideCmPopup::hook( sdk::ICvar* cvar ) {
		if( !cvar ) {
			fail( "the engine's VEngineCvar007 wasn't found; the stock challenge mode popups stay" );
			return false;
		}
		if( !m_open.install( cvar, "leaderboard_open", &leaderboard_open ) || !m_show.install( cvar, "+leaderboard", &show_leaderboard ) ) {
			m_open.remove( );
			m_show.remove( );
			fail( "leaderboard_open or +leaderboard isn't a console command of this game; the stock challenge mode popups stay" );
			return false;
		}
		return true;
	}

	// until the client module is loaded, about once a second; then once.
	void HideCmPopup::on_frame( void* context, const frame_event_t& ) {
		auto* hide = static_cast< HideCmPopup* >( context );
		if( hide->m_frames++ % find_interval_frames != 0 )
			return;

		if( !Module{ game::portal2_engine_signatures( ).client_module } )
			return;

		hide->m_sources.m_events->remove_listener< frame_event_t >( &on_frame, context );
		hide->hook( hide->m_sources.m_cvar( hide->m_sources.m_context ) );
	}

	void P2SR_CDECL HideCmPopup::leaderboard_open( const sdk::CCommand& command ) {
		HideCmPopup* hide = m_instance;
		if( !hide )
			return;
		if( hide->m_enabled.load( std::memory_order_relaxed ) && drops_open( command ) ) {
			hide->dropped( command );
			return;
		}
		hide->m_open.call_original( command );
	}

	void P2SR_CDECL HideCmPopup::show_leaderboard( const sdk::CCommand& command ) {
		HideCmPopup* hide = m_instance;
		if( !hide )
			return;
		if( hide->m_enabled.load( std::memory_order_relaxed ) && drops_open( command ) ) {
			hide->dropped( command );
			return;
		}
		hide->m_show.call_original( command );
	}

}

#include "taunt_accepts.h"

#include "clock.h"
#include "console.h"
#include "fixes.h"

#include <cstring>

namespace p2sr {

	namespace {
		constexpr const char* accept_command{ "taunt team_accept" };
	}

	TauntAccepts* TauntAccepts::m_instance{ };

	bool accept_pace_t::due( double now ) noexcept {
		if( now < m_next )
			return false;

		m_next = now + interval;
		return true;
	}

	TauntAccepts::TauntAccepts( )
	    : Feature{ "pace_taunt_accepts",
	               "accept a coop partner's taunt every two ticks instead of in every frame, which made the server drop "
	               "the player at high frame rates" } {
		goes_in( stage_t::first_frame );
		needs< Fixes >( );
	}

	TauntAccepts::~TauntAccepts( ) {
		remove( );
	}

	void TauntAccepts::install( ) {
		m_held_back.store( 0, std::memory_order_relaxed );
		m_paces    = { };
		m_instance = this;

		sdk::IVEngineClient* const engine = get< Fixes >( ).interfaces( ).engine_client( );
		if( !engine || !m_ClientCmd.install< &ClientCmd >( &engine->ClientCmd, get< Fixes >( ).modules( ).m_engine ) )
			fail( "the engine's command call wasn't found on this build; a taunt with a partner can end the game at "
			      "high frame rates" );
	}

	void TauntAccepts::remove( ) {
		if( m_instance != this )
			return;

		m_ClientCmd.remove( );
		m_instance = nullptr;
	}

	std::string TauntAccepts::detail( ) const {
		return std::to_string( m_held_back.load( std::memory_order_relaxed ) ) + " taunt accepts held back";
	}

	void TauntAccepts::ClientCmd( sdk::IVEngineClient* engine, const char* command ) {
		if( !m_instance || !m_instance->spare( engine, command ) )
			m_ClientCmd.original( engine, command );
	}

	bool TauntAccepts::spare( sdk::IVEngineClient* engine, const char* command ) noexcept {
		if( !on( ) || !command || std::strcmp( command, accept_command ) != 0 )
			return false;

		// the server counts each player's commands on their own.
		const int player = engine->GetActiveSplitScreenPlayerSlot( );
		if( player < 0 || player >= static_cast< int >( m_paces.size( ) ) || m_paces[ player ].due( steady_seconds( ) ) )
			return false;

		m_held_back.fetch_add( 1, std::memory_order_relaxed );
		return true;
	}

}

#include "steam_logon.h"

#include "console.h"

namespace p2sr {

	SteamLogon* SteamLogon::m_instance{ };

	bool steam_logon_kept( std::int32_t reason ) noexcept {
		return reason == sdk::k_EDenySteamConnectionLost || reason == sdk::k_EDenySteamConnectionError ||
		       reason == sdk::k_EDenySteamResponseTimedOut;
	}

	SteamLogon::SteamLogon( )
	    : Feature{ "keep_steam_logon",
	               "keep a coop partner connected when Steam fails to confirm their logon or answers too late, instead "
	               "of dropping them with No Steam logon" } {
		row( "Fixes", "Keep partner when Steam fails", "They stay connected when Steam can't confirm their logon." );
		goes_in( stage_t::first_frame );
	}

	SteamLogon::~SteamLogon( ) {
		remove( );
	}

	void SteamLogon::install( ) {
		m_kept.store( 0, std::memory_order_relaxed );
		m_instance = this;

		// the host's side, then the guest's.
		if( m_DropDenied.install< &DropDenied >( &sdk::CSteam3Server::DropDenied ) &&
		    m_Run.install< &Run >( &sdk::CSteam3ClientDenyCallback::table->Run, sdk::engine( ) ) )
			return;

		fail( sdk::CSteam3Server::DropDenied.signature( ).ported( )
		          ? "the engine's Steam deny handlers weren't found on this build; a failed Steam logon check drops the "
		            "player as the game has it"
		          : "not ported to this OS yet" );
	}

	void SteamLogon::remove( ) {
		if( m_instance != this )
			return;

		m_Run.remove( );
		m_DropDenied.remove( );
		m_instance = nullptr;
	}

	std::string SteamLogon::detail( ) const {
		return std::to_string( m_kept.load( std::memory_order_relaxed ) ) + " Steam denies ignored";
	}

	bool SteamLogon::keep( std::int32_t reason, const char* where ) noexcept {
		if( !on( ) || !steam_logon_kept( reason ) )
			return false;

		// a deny is rare, so each one gets a line, for the player and the tests.
		m_kept.fetch_add( 1, std::memory_order_relaxed );
		console_detail( "[p2sr] keep_steam_logon: Steam couldn't confirm a logon (reason %d); %s stays connected\n",
		                reason, where );

		return true;
	}

	void SteamLogon::DropDenied( sdk::CSteam3Server* server, void* client, std::int32_t reason, const char* text ) {
		if( !m_instance || !m_instance->keep( reason, "the player" ) )
			m_DropDenied.original( server, client, reason, text );
	}

	void SteamLogon::Run( sdk::CSteam3ClientDenyCallback* callback, sdk::ClientGameServerDeny_t* deny ) {
		if( !m_instance || !deny || !m_instance->keep( deny->m_uReason, "this game" ) )
			m_Run.original( callback, deny );
	}

}

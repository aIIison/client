#include "steam_logon.h"

#include "console.h"

namespace p2sr {

	SteamLogon* SteamLogon::m_instance{ };

	bool steam_logon_kept( std::int32_t reason ) noexcept {
		return reason == sdk::k_EDenySteamConnectionLost || reason == sdk::k_EDenySteamConnectionError ||
		       reason == sdk::k_EDenySteamResponseTimedOut;
	}

	SteamLogon::~SteamLogon( ) {
		remove( );
	}

	bool SteamLogon::install( ) {
		if( m_instance )
			return false;

		m_kept.store( 0, std::memory_order_relaxed );
		m_instance = this;

		// the host's side, then the guest's.
		if( m_DropDenied.install< &DropDenied >( &sdk::CSteam3Server::DropDenied ) &&
		    m_Run.install< &Run >( &sdk::CSteam3ClientDenyCallback::table->Run, sdk::engine( ) ) )
			return true;

		remove( );
		return false;
	}

	void SteamLogon::remove( ) {
		if( m_instance != this )
			return;

		m_Run.remove( );
		m_DropDenied.remove( );
		m_instance = nullptr;
	}

	bool SteamLogon::keep( std::int32_t reason, const char* where ) noexcept {
		if( !m_enabled.load( std::memory_order_relaxed ) || !steam_logon_kept( reason ) )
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

#include "steam_logon.h"

#include "console.h"

namespace p2sr {

	SteamLogon* SteamLogon::m_instance{ };

	bool steam_logon_kept( std::int32_t reason ) noexcept {
		return reason == steam_deny_connection_lost || reason == steam_deny_connection_error ||
		       reason == steam_deny_response_timed_out;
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
		if( m_server_deny.install< &on_drop_denied >( &sdk::CSteam3Server::DropDenied ) &&
		    m_client_deny.install< &on_client_deny >( &sdk::CSteam3ClientDenyCallback::table->Run, sdk::engine( ) ) )
			return true;

		remove( );
		return false;
	}

	void SteamLogon::remove( ) {
		if( m_instance != this )
			return;

		m_client_deny.remove( );
		m_server_deny.remove( );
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

	void SteamLogon::on_drop_denied( sdk::CSteam3Server* server, void* client, std::int32_t reason, const char* text ) {
		if( !m_instance || !m_instance->keep( reason, "the player" ) )
			m_server_deny.original( server, client, reason, text );
	}

	void SteamLogon::on_client_deny( sdk::CSteam3ClientDenyCallback* callback, sdk::ClientGameServerDeny_t* deny ) {
		if( !m_instance || !deny || !m_instance->keep( deny->m_uReason, "this game" ) )
			m_client_deny.original( callback, deny );
	}

}

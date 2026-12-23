#include "steam_logon.h"

#include "console.h"
#include "fixes_signatures.h"

namespace p2sr {

	SteamLogon*                                 SteamLogon::m_instance{ };
	std::atomic< SteamLogon::server_deny_fn_t > SteamLogon::m_server_original{ };

	bool steam_logon_kept( std::int32_t reason ) noexcept {
		return reason == steam_deny_connection_lost || reason == steam_deny_connection_error ||
		       reason == steam_deny_response_timed_out;
	}

	SteamLogon::~SteamLogon( ) {
		remove( );
	}

	bool SteamLogon::install( const portal2_modules_t& modules ) {
		if( m_instance || m_server_deny.installed( ) || m_client_deny.installed( ) )
			return false;

		const game::fixes_signatures_t* game = game::fixes( );
		if( !modules.m_engine || !game )
			return false;

		if( !game->steam_server_deny || !game->steam_client_deny_callback )
			return false;

		// the callback's vtable is only for this kind of callback, so replacing its Run slot touches
		// nothing else (docs/re/server_fixes.md).
		const Address server   = modules.m_engine.find( game->steam_server_deny );
		const Address callback = modules.m_engine.find( game->steam_client_deny_callback );

		void** vtable = callback ? callback.operand< void** >( game->xref_steam_client_deny_vtable ) : nullptr;
		if( !server || !vtable ||
		    !modules.m_engine.contains( Address{ vtable }, sizeof( void* ) * ( game->steam_callback_run_slot + 1 ) ) )
			return false;

		// the host's side.
		m_kept.store( 0, std::memory_order_relaxed );
		m_instance = this;

		if( !m_server_deny.install( server.as< void* >( ), game->steam_server_deny_prologue,
		                            reinterpret_cast< void* >( &ServerDeny ) ) ) {
			m_instance = nullptr;
			return false;
		}

		m_server_original.store( reinterpret_cast< server_deny_fn_t >( m_server_deny.trampoline( ) ),
		                         std::memory_order_release );

		// the guest's side.
		if( !m_client_deny.install( vtable + game->steam_callback_run_slot,
		                            reinterpret_cast< void* >( &ClientDenyRun ) ) ) {
			remove( );
			return false;
		}

		return true;
	}

	void SteamLogon::remove( ) {
		m_client_deny.remove( );

		if( m_server_deny.remove( ) )
			m_server_original.store( nullptr, std::memory_order_release );

		if( m_instance == this )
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

	void P2SR_THISCALL_HOOK SteamLogon::ServerDeny( void* server P2SR_EDX, void* client, std::int32_t reason,
	                                                const char* text ) {
		const server_deny_fn_t original = m_server_original.load( std::memory_order_acquire );
		SteamLogon*            self     = m_instance;
		if( self && self->keep( reason, "the player" ) )
			return;

		if( original )
			original( server, client, reason, text );
	}

	void P2SR_THISCALL_HOOK SteamLogon::ClientDenyRun( void* callback P2SR_EDX, sdk::ClientGameServerDeny_t* param ) {
		SteamLogon* self     = m_instance;
		const auto  original = self ? self->m_client_deny.previous< callback_run_fn_t >( ) : nullptr;
		if( !original )
			return;

		if( param && self->keep( param->m_uReason, "this game" ) )
			return;

		original( callback, param );
	}

}

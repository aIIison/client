#pragma once

#include "engine/steam3.h"
#include "typed_hook.h"

#include <atomic>
#include <cstdint>

namespace p2sr {

	// whether the connection stays for a deny with this reason: the failures of Steam's own check, which aren't
	// findings against the player. every other one drops as the game has it: an old game, no license, a VAC ban, a kick,
	// and above all not logged on (3), as the moderators can't allow what could help a copy without a Steam logon.
	bool steam_logon_kept( std::int32_t reason ) noexcept;

	// keep_steam_logon (docs/re/server_fixes.md): a coop partner isn't dropped when Steam fails to confirm their logon.
	// the game drops a player on the host, when Steam denies the guest, and in the guest's own game; while the row is
	// on, both ignore a deny steam_logon_kept says yes to. game thread only.
	class SteamLogon {
	public:
		SteamLogon( ) = default;
		~SteamLogon( );
		SteamLogon( const SteamLogon& )            = delete;
		SteamLogon& operator=( const SteamLogon& ) = delete;

		// hooks both places in the engine. false, changing nothing, when either isn't found.
		bool install( );
		void remove( );

		void set_enabled( bool enabled ) noexcept {
			m_enabled.store( enabled, std::memory_order_relaxed );
		}

		bool installed( ) const noexcept {
			return m_DropDenied.installed( ) && m_Run.installed( );
		}

		// denies ignored so far.
		std::uint32_t kept_count( ) const noexcept {
			return m_kept.load( std::memory_order_relaxed );
		}

	private:
		// the host drops a client, and the guest's own game hears of it.
		static void DropDenied( sdk::CSteam3Server* server, void* client, std::int32_t reason, const char* text );
		static void Run( sdk::CSteam3ClientDenyCallback* callback, sdk::ClientGameServerDeny_t* deny );

		static SteamLogon* m_instance;

		static inline Hook< void( sdk::CSteam3Server*, void*, std::int32_t, const char* ) >         m_DropDenied;
		static inline Hook< void( sdk::CSteam3ClientDenyCallback*, sdk::ClientGameServerDeny_t* ) > m_Run;

		// whether this deny is ignored, which it logs: the row is on and the reason is one to keep.
		bool keep( std::int32_t reason, const char* where ) noexcept;

		std::atomic_bool             m_enabled{ };
		std::atomic< std::uint32_t > m_kept{ };
	};

}

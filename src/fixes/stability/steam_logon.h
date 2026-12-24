#pragma once

#include "engine/steam3.h"
#include "typed_hook.h"

#include <atomic>
#include <cstdint>

namespace p2sr {

	// the reasons for a deny (Steam's EDenyReason) the client keeps a connection through: the server lost its Steam
	// connection, got an error on it, or Steam didn't answer in time. all three are failures of Steam's check, not
	// findings against the player.
	inline constexpr std::int32_t steam_deny_connection_lost{ 11 };
	inline constexpr std::int32_t steam_deny_connection_error{ 12 };
	inline constexpr std::int32_t steam_deny_response_timed_out{ 13 };

	// whether the connection stays for a deny with this reason. every other one drops as the game has it: an old game,
	// no license, a VAC ban, the account in use elsewhere, a kick, and above all not logged on (3), as the speedrun
	// moderators can't allow anything that could help a copy without a valid Steam logon.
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
			return m_server_deny.installed( ) && m_client_deny.installed( );
		}

		// denies ignored so far.
		std::uint32_t kept_count( ) const noexcept {
			return m_kept.load( std::memory_order_relaxed );
		}

	private:
		// the host drops a client, and the guest's own game hears of it.
		static void on_drop_denied( sdk::CSteam3Server* server, void* client, std::int32_t reason, const char* text );
		static void on_client_deny( sdk::CSteam3ClientDenyCallback* callback, sdk::ClientGameServerDeny_t* deny );

		static SteamLogon* m_instance;

		static inline Hook< void( sdk::CSteam3Server*, void*, std::int32_t, const char* ) >         m_server_deny;
		static inline Hook< void( sdk::CSteam3ClientDenyCallback*, sdk::ClientGameServerDeny_t* ) > m_client_deny;

		// whether this deny is ignored, which it logs: the row is on and the reason is one to keep.
		bool keep( std::int32_t reason, const char* where ) noexcept;

		std::atomic_bool             m_enabled{ };
		std::atomic< std::uint32_t > m_kept{ };
	};

}

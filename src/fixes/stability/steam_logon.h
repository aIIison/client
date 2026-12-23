#pragma once

#include "abi.h"
#include "detour.h"
#include "hook.h"
#include "interfaces/steam.h"
#include "portal2_context.h"

#include <atomic>
#include <cstdint>

namespace p2sr {

	// the reasons for a deny (Steam's EDenyReason) the client keeps a connection through: the server lost
	// its Steam connection, got an error on it, or Steam didn't answer in time. all three are failures of
	// Steam's check, not findings against the player. the game drops the player with "No Steam logon", or
	// "Client timed out" for the last.
	inline constexpr std::int32_t steam_deny_connection_lost{ 11 };
	inline constexpr std::int32_t steam_deny_connection_error{ 12 };
	inline constexpr std::int32_t steam_deny_response_timed_out{ 13 };

	// whether the connection stays for a deny with this reason. every other one drops as the game has it:
	// an old game, no license, a VAC ban, the account in use elsewhere, a kick, and above all not logged on
	// (3), as the speedrun moderators can't allow anything that could help a copy without a valid Steam
	// logon.
	bool steam_logon_kept( std::int32_t reason ) noexcept;

	// keep_steam_logon (docs/re/server_fixes.md): a coop partner isn't dropped when Steam fails to confirm
	// their logon. the game drops a player in two places: on the host, when Steam denies or kicks the
	// guest, and in the guest's own game, when Steam says the server denied it. while the row is on, both
	// ignore a deny steam_logon_kept says yes to. it changes neither gameplay nor timing, so it is on by
	// default. game thread only, where Steam's callbacks run.
	class SteamLogon {
	public:
		SteamLogon( ) = default;
		~SteamLogon( );
		SteamLogon( const SteamLogon& )            = delete;
		SteamLogon& operator=( const SteamLogon& ) = delete;

		// hooks both places in the engine. false, changing nothing, when either signature isn't on this OS
		// or doesn't match.
		bool install( const portal2_modules_t& modules );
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
		// CSteam3Server's helper, which drops a client for a reason, with Steam's text for a kick.
		using server_deny_fn_t = void( P2SR_THISCALL* )( void* server, void* client, std::int32_t reason,
		                                                 const char* text );

		// CCallback< CSteam3Client, ClientGameServerDeny_t >::Run( param ).
		using callback_run_fn_t = void( P2SR_THISCALL* )( void* callback, sdk::ClientGameServerDeny_t* param );

		static void P2SR_THISCALL_HOOK ServerDeny( void* server P2SR_EDX, void* client, std::int32_t reason,
		                                           const char* text );
		static void P2SR_THISCALL_HOOK ClientDenyRun( void* callback P2SR_EDX, sdk::ClientGameServerDeny_t* param );

		static SteamLogon* m_instance;

		// static: when another tool patched over ours, remove( ) leaves the detour in, and it still needs
		// the original.
		static std::atomic< server_deny_fn_t > m_server_original;

		// whether this deny is ignored, which it logs: the row is on and the reason is one to keep.
		bool keep( std::int32_t reason, const char* where ) noexcept;

		Detour                       m_server_deny;
		VmtHook                      m_client_deny;
		std::atomic_bool             m_enabled{ };
		std::atomic< std::uint32_t > m_kept{ };
	};

}

#pragma once

#include "engine/steam3.h"
#include "feature.h"
#include "typed_hook.h"

#include <atomic>
#include <cstdint>
#include <string>

namespace p2sr {

	// whether the connection stays for a deny with this reason: the failures of Steam's own check, which aren't
	// findings against the player. every other one drops as the game has it: an old game, no license, a VAC ban, a kick,
	// and above all not logged on (3), as the moderators can't allow what could help a copy without a Steam logon.
	bool steam_logon_kept( std::int32_t reason ) noexcept;

	// keep_steam_logon (docs/re/server_fixes.md): a coop partner isn't dropped when Steam fails to confirm their logon.
	// the game drops a player on the host, when Steam denies the guest, and in the guest's own game; while the row is
	// on, both ignore a deny steam_logon_kept says yes to. game thread only.
	class SteamLogon : public Feature< SteamLogon > {
	public:
		SteamLogon( );
		~SteamLogon( ) override;

		// hooks both places in the engine, or neither.
		void install( ) override;
		void remove( ) override;

		// the denies ignored so far.
		std::string detail( ) const override;

	private:
		// the host drops a client, and the guest's own game hears of it.
		static void DropDenied( sdk::CSteam3Server* server, void* client, std::int32_t reason, const char* text );
		static void Run( sdk::CSteam3ClientDenyCallback* callback, sdk::ClientGameServerDeny_t* deny );

		static SteamLogon* m_instance;

		static inline Hook< void( sdk::CSteam3Server*, void*, std::int32_t, const char* ) >         m_DropDenied;
		static inline Hook< void( sdk::CSteam3ClientDenyCallback*, sdk::ClientGameServerDeny_t* ) > m_Run;

		// whether this deny is ignored, which it logs: the row is on and the reason is one to keep.
		bool keep( std::int32_t reason, const char* where ) noexcept;

		std::atomic< std::uint32_t > m_kept{ };
	};

}

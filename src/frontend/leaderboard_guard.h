#pragma once

#include "challenge_mode/cm_finish.h"
#include "component.h"
#include "events.h"
#include "matchmaking/player_local.h"
#include "typed_hook.h"

#include <cstdint>
#include <string>

namespace p2sr {

	// keeps the game from uploading a challenge mode finish that doesn't count (docs/re/frontend.md, "The challenge
	// mode leaderboard upload"): a hook on PlayerLocal::UpdateLeaderboardData's vtable slot asks each time whether it
	// does. on a no nothing is uploaded. it has no row: nobody can switch it off. game thread only.
	class LeaderboardGuard : public SelfAdding< LeaderboardGuard, Component > {
	public:
		LeaderboardGuard( );
		~LeaderboardGuard( ) override;

		// waits for matchmaking, then hooks the call once.
		void        install( ) override;
		void        remove( ) override;
		std::string status( ) const override;

		// what decides whether the game may upload a finish: the timer's attempt and its legality, and test mode.
		cm::upload_check_t upload_check( ) const;

		// the guard is in: an illegal finish can't reach the boards.
		bool hooked( ) const noexcept {
			return m_UpdateLeaderboardData.installed( );
		}

	private:
		static LeaderboardGuard* m_instance;

		static void UpdateLeaderboardData( sdk::PlayerLocal* player, sdk::KeyValues* finish );

		static inline Hook< void( sdk::PlayerLocal* player, sdk::KeyValues* finish ) > m_UpdateLeaderboardData;

		void on_frame( const frame_event_t& event );
		void hook( );

		std::uint32_t m_frames{ };
		std::uint32_t m_kept{ };    // uploads kept back
		std::uint32_t m_passed{ };  // and those that went through
	};

}

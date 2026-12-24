#pragma once

#include "events.h"
#include "matchmaking/player_local.h"
#include "typed_hook.h"

#include <cstdint>

namespace p2sr {

	// keeps the game from uploading a challenge mode finish that doesn't count (docs/re/frontend.md, "The challenge
	// mode leaderboard upload"): a hook on PlayerLocal::UpdateLeaderboardData's vtable slot asks the client each time.
	// on a no, or no answer, nothing is uploaded. game thread only.
	class LeaderboardGuard {
	public:
		// whether the game may upload this finish. when it may not, why is a short phrase ("cheats were
		// on").
		using allowed_fn_t = bool ( * )( void* context, const char*& why );

		// why the call couldn't be hooked, as one sentence.
		using failed_fn_t = void ( * )( void* context, const char* why );

		struct sources_t {
			Events*      m_events;
			allowed_fn_t m_allowed;  // null: nothing is ever uploaded
			failed_fn_t  m_failed;   // may be null
			void*        m_context;
		};

		LeaderboardGuard( ) = default;
		~LeaderboardGuard( );
		LeaderboardGuard( const LeaderboardGuard& )            = delete;
		LeaderboardGuard& operator=( const LeaderboardGuard& ) = delete;

		// waits for matchmaking, then hooks the call once.
		bool install( const sources_t& sources );
		void remove( );

		// the guard is in: an illegal finish can't reach the boards.
		bool hooked( ) const noexcept {
			return m_UpdateLeaderboardData.installed( );
		}

		// how many uploads were kept back, and how many went through.
		std::uint32_t kept( ) const noexcept {
			return m_kept;
		}

		std::uint32_t passed( ) const noexcept {
			return m_passed;
		}

		// hooks the call. false, having told m_failed why, when it isn't found.
		bool hook( );

	private:
		static LeaderboardGuard* m_instance;

		static void UpdateLeaderboardData( sdk::PlayerLocal* player, sdk::KeyValues* finish );

		static inline Hook< void( sdk::PlayerLocal* player, sdk::KeyValues* finish ) > m_UpdateLeaderboardData;

		void on_frame( const frame_event_t& event );
		void fail( const char* why );

		sources_t     m_sources{ };
		std::uint32_t m_frames{ };
		std::uint32_t m_kept{ };
		std::uint32_t m_passed{ };
	};

}

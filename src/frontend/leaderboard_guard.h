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
	// mode leaderboard upload"): a hook on PlayerLocal::UpdateLeaderboardData's vtable slot asks the client each time.
	// on a no, or no answer, nothing is uploaded. it has no row: nobody can switch it off. game thread only.
	class LeaderboardGuard : public SelfAdding< LeaderboardGuard, Component > {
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

		LeaderboardGuard( );
		~LeaderboardGuard( ) override;

		void        install( ) override;
		std::string status( ) const override;

		// what decides whether the game may upload a finish: the timer's attempt and its legality, and test mode.
		cm::upload_check_t upload_check( ) const;

		// waits for matchmaking, then hooks the call once.
		bool install( const sources_t& sources );
		void remove( ) override;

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
		void hook_failed( const char* why );

		// what the client says of a finish (leaderboard_guard_client.cpp).
		bool may_upload( const char*& why ) const;
		void list_problem( const char* why );

		sources_t     m_sources{ };
		std::uint32_t m_frames{ };
		std::uint32_t m_kept{ };
		std::uint32_t m_passed{ };
	};

}

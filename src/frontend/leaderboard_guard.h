#pragma once

#include "abi.h"
#include "events.h"
#include "hook.h"

#include <cstdint>

namespace p2sr {

	// the game's own challenge mode leaderboard upload, kept from running for
	// a finish that doesn't count (#326). At the end of a chamber the server
	// sends its client the KeyValues write_leaderboard with the time and the
	// portals; matchmaking hands it to the player's
	// PlayerLocal::UpdateLeaderboardData, which writes the Steam leaderboards
	// (docs/re/frontend.md, "The challenge mode leaderboard upload"). That one
	// call is hooked through its vtable slot. Each time it runs, the client
	// is asked whether the finish may go to the boards: yes, and the game's
	// own upload runs as it always does; no (an illegal attempt, test mode, or
	// no answer at all), and nothing is uploaded. The stock popups play no
	// part in it. Everything on the game thread.
	class LeaderboardGuard {
	public:
		// whether the game may upload the finish it is about to; why not as a
		// short phrase ("cheats were on") when it may not.
		using allowed_fn_t = bool ( * )( void* context, const char*& why );

		// the call couldn't be hooked; why, as one sentence.
		using failed_fn_t = void ( * )( void* context, const char* why );

		struct sources_t {
			Events*      m_events;
			allowed_fn_t m_allowed;  // null: nothing is ever uploaded
			failed_fn_t  m_failed;   // may be null
			void*        m_context;
		};

		// how many frames apart matchmaking is looked for until it's loaded.
		static constexpr std::uint32_t find_interval_frames{ 60 };

		LeaderboardGuard( ) = default;
		~LeaderboardGuard( );
		LeaderboardGuard( const LeaderboardGuard& )            = delete;
		LeaderboardGuard& operator=( const LeaderboardGuard& ) = delete;

		// this OS has the call's signature.
		static bool supported( ) noexcept;

		// listens to frames until matchmaking is loaded, then hooks the call
		// once and stops listening.
		bool install( const sources_t& sources );
		void remove( );

		// the upload goes through the guard: an illegal finish can't reach the boards.
		bool hooked( ) const noexcept {
			return m_update.installed( );
		}

		// uploads kept from running and let through since install.
		std::uint32_t kept( ) const noexcept {
			return m_kept;
		}

		std::uint32_t passed( ) const noexcept {
			return m_passed;
		}

		// hooks the call now; false (and m_failed told why) when it isn't
		// found. install( ) calls it once matchmaking is loaded.
		bool hook( );

	private:
		static LeaderboardGuard* m_instance;

		static void P2SR_THISCALL_HOOK UpdateLeaderboardData( void* self P2SR_EDX, void* key_values );
		static void                    on_frame( void* context, const frame_event_t& event );

		void fail( const char* why );

		sources_t     m_sources{ };
		VmtHook       m_update;
		std::uint32_t m_frames{ };
		std::uint32_t m_kept{ };
		std::uint32_t m_passed{ };
	};

}

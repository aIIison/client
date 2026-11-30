#pragma once

#include "console_commands.h"
#include "events.h"

#include <atomic>
#include <cstdint>

namespace p2sr {

	// hide_cm_popup (#167): the game's own challenge mode stats popups never
	// show. The server opens them with two client commands
	// (docs/re/frontend.md, "Challenge mode popups"): `+leaderboard 4`
	// about 3.5 s into a chamber (the board at the start of a run) and
	// `leaderboard_open 1` when the chamber is finished (time, portals and
	// the friends' board). Both are the client module's own console
	// commands, so their callbacks are wrapped through the engine's ICvar:
	// no signature. While the row is on the opening calls are dropped;
	// `leaderboard_open 0` (close) and `-leaderboard` still go through.
	// The score itself is written by the server's write_leaderboard command,
	// which this leaves alone. Everything on the game thread.
	class HideCmPopup {
	public:
		// the commands couldn't be wrapped on this game; why, as one sentence.
		using failed_fn_t = void ( * )( void* context, const char* why );

		// the engine's console; null while it isn't reached yet.
		using cvar_fn_t = sdk::ICvar* (*)( void* context );

		struct sources_t {
			Events*     m_events;
			cvar_fn_t   m_cvar;
			failed_fn_t m_failed;  // may be null
			void*       m_context;
		};

		// how many frames apart the client module is looked for until it's loaded.
		static constexpr std::uint32_t find_interval_frames{ 60 };

		HideCmPopup( ) = default;
		~HideCmPopup( );
		HideCmPopup( const HideCmPopup& )            = delete;
		HideCmPopup& operator=( const HideCmPopup& ) = delete;

		// listens to frames until the client module is there, then wraps the
		// commands once and stops listening.
		bool install( const sources_t& sources );
		void remove( );

		// off: the stock popups open again from the next command on.
		void set_enabled( bool enabled ) noexcept {
			m_enabled.store( enabled, std::memory_order_relaxed );
		}

		// both commands are wrapped.
		bool hooked( ) const noexcept {
			return m_open.installed( ) && m_show.installed( );
		}

		// whether a command line is one the row drops: `leaderboard_open`
		// with a first argument other than 0, and `+leaderboard`. Pure, for the tests.
		static bool drops_open( const sdk::CCommand& command ) noexcept;

		// wraps the commands in cvar now; false (and m_failed told why) when
		// either is missing. install( ) calls it once the client module loads.
		bool hook( sdk::ICvar* cvar );

	private:
		static HideCmPopup*    m_instance;
		static void P2SR_CDECL leaderboard_open( const sdk::CCommand& command );
		static void P2SR_CDECL show_leaderboard( const sdk::CCommand& command );
		static void            on_frame( void* context, const frame_event_t& event );

		void fail( const char* why );
		void dropped( const sdk::CCommand& command );

		sources_t        m_sources{ };
		CommandWrap      m_open;  // leaderboard_open
		CommandWrap      m_show;  // +leaderboard
		std::uint32_t    m_frames{ };
		std::atomic_bool m_enabled{ true };
	};

}

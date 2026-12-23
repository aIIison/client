#pragma once

#include "console_commands.h"
#include "detour.h"
#include "events.h"

#include <atomic>
#include <cstddef>
#include <cstdint>

namespace p2sr {

	// hide_cm_popup: the game's own challenge mode popups never show (docs/re/frontend.md, "Challenge mode
	// popups"). the server opens them with commands of the client module, which are wrapped: `+leaderboard
	// 4` early in a chamber, and `leaderboard_open 1` at the finish. closing them still works, and the
	// score isn't touched. after a run with cheats the server sends the ChallengeModeCheatSession message
	// instead, whose handler opens a dialog and is detoured. game thread only.
	class HideCmPopup {
	public:
		// why something couldn't go in, as one sentence.
		using failed_fn_t = void ( * )( void* context, const char* why );

		// the engine's console, or null while it can't be reached yet.
		using cvar_fn_t = sdk::ICvar* (*)( void* context );

		struct sources_t {
			Events*   m_events;
			cvar_fn_t m_cvar;

			// the commands couldn't be wrapped, so the row does nothing. may be null.
			failed_fn_t m_failed;

			// only the popup after a run with cheats stays. may be null.
			failed_fn_t m_problem;

			void* m_context;
		};

		HideCmPopup( ) = default;
		~HideCmPopup( );
		HideCmPopup( const HideCmPopup& )            = delete;
		HideCmPopup& operator=( const HideCmPopup& ) = delete;

		// waits for the client module, then puts everything in once.
		bool install( const sources_t& sources );
		void remove( );

		// off, the stock popups open again, from the next command on.
		void set_enabled( bool enabled ) noexcept {
			m_enabled.store( enabled, std::memory_order_relaxed );
		}

		// both commands are wrapped.
		bool hooked( ) const noexcept {
			return m_open.installed( ) && m_show.installed( );
		}

		// whether the row drops this command: `leaderboard_open` with a first argument other than 0, and
		// `+leaderboard`.
		static bool drops_open( const sdk::CCommand& command ) noexcept;

		// wraps both commands. false, having told m_failed why, when one is missing.
		bool hook( sdk::ICvar* cvar );

		// detours the ChallengeModeCheatSession handler, moving the first prologue bytes of it. false,
		// having told m_problem why, when it is null or can't be patched.
		bool hook_cheat_session( void* handler, std::size_t prologue );

		// the cheated-run popup's handler is detoured.
		bool cheat_session_hooked( ) const noexcept {
			return m_cheat_session.installed( );
		}

	private:
		using cheat_session_fn_t = void( P2SR_CDECL* )( void* message );

		static HideCmPopup*    m_instance;
		static void P2SR_CDECL leaderboard_open( const sdk::CCommand& command );
		static void P2SR_CDECL show_leaderboard( const sdk::CCommand& command );
		static void P2SR_CDECL cheat_session( void* message );

		void on_frame( const frame_event_t& event );

		// says in the console and to the sources what couldn't go in.
		void fail( const char* why );
		void problem( const char* why );

		// a wrapped command ran: drops it, or lets the game have it.
		void run( const sdk::CCommand& command, const CommandWrap& wrap ) const;

		sources_t        m_sources{ };
		CommandWrap      m_open;           // leaderboard_open
		CommandWrap      m_show;           // +leaderboard
		Detour           m_cheat_session;  // the ChallengeModeCheatSession handler
		std::uint32_t    m_frames{ };
		std::atomic_bool m_enabled{ true };

		// static: when another tool patched over ours, remove( ) leaves the detour in, and it still needs
		// the original.
		static std::atomic< cheat_session_fn_t > m_cheat_session_original;
	};

}

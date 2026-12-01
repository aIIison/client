#pragma once

#include "console_commands.h"
#include "events.h"
#include "game_state.h"

#include <cstddef>
#include <cstdint>

namespace p2sr {

	// a `map` from a challenge mode session (#158): the game's own `map`
	// command, run while challenge mode plays, shuts the server down and then
	// never loads the new map (or hangs); leaving the map first works, which
	// is why the client's own map starts run `disconnect; map` (#140). This
	// wraps the engine's `map` command (CommandWrap, as hide_cm_popup does)
	// and turns such a call into `disconnect; map <same arguments>`; any other
	// `map` goes through unchanged, and so does the match session's own (a
	// chamber started from inside one, #343). Everything on the game thread.
	class MapFromChallenge {
	public:
		using cvar_fn_t   = sdk::ICvar* (*)( void* context );
		using run_fn_t    = bool ( * )( void* context, const char* command );
		using failed_fn_t = void ( * )( void* context, const char* why );

		struct sources_t {
			Events*             m_events;
			const game_state_t* m_state;
			cvar_fn_t           m_cvar;
			run_fn_t            m_run;
			failed_fn_t         m_failed;  // may be null
			void*               m_context;
		};

		// whether a `map` now has to leave the challenge mode map first.
		static bool needs_disconnect( const game_state_t& state ) noexcept;

		// the match session's own `map <name> reserved`, which the server
		// runs when a new session starts its map (docs/re/frontend.md): a
		// disconnect before it would end that session too (#343).
		static bool session_map( const sdk::CCommand& command ) noexcept;

		// the command line that leaves the map, then runs the same `map`:
		// "disconnect; map <arguments>". false when it doesn't fit in size, or
		// an argument could end the command early (a ';', a quote or a line
		// break); the call then goes through as it was.
		static bool forward_line( const sdk::CCommand& command, char* out, std::size_t size ) noexcept;

		MapFromChallenge( ) = default;
		~MapFromChallenge( );
		MapFromChallenge( const MapFromChallenge& )            = delete;
		MapFromChallenge& operator=( const MapFromChallenge& ) = delete;

		// listens to frames until the engine's console is reached, then wraps
		// `map` once and stops listening.
		bool install( const sources_t& sources );
		void remove( );

		// wraps `map` in cvar now; false (and m_failed told why) without it.
		bool hook( sdk::ICvar* cvar );

		bool hooked( ) const noexcept {
			return m_map.installed( );
		}

		std::uint32_t forwarded( ) const noexcept {
			return m_forwarded;
		}

	private:
		static MapFromChallenge* m_instance;
		static void P2SR_CDECL   map( const sdk::CCommand& command );
		static void              on_frame( void* context, const frame_event_t& event );

		void fail( const char* why );

		sources_t     m_sources{ };
		CommandWrap   m_map;
		bool          m_forwarding{ };  // our own `disconnect; map` is on its way
		std::uint32_t m_forwarded{ };
	};

}

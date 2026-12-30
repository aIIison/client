#pragma once

#include "callback.h"
#include "component.h"
#include "console_commands.h"
#include "events.h"
#include "game_state.h"

#include <cstddef>
#include <cstdint>

namespace p2sr {

	// the game's own `map` command, run while challenge mode plays, shuts the server down and then never loads the new
	// map, or hangs. leaving the map first works. so this wraps the command and turns such a call into `disconnect;
	// map <same arguments>`. every other `map` goes through unchanged. game thread only.
	class MapFromChallenge : public SelfAdding< MapFromChallenge, Component > {
	public:
		// the engine's console, or null while it can't be reached yet.
		using cvar_fn_t = sdk::ICvar* (*)( void* context );

		// why the command couldn't be wrapped, as one sentence.
		using failed_fn_t = void ( * )( void* context, const char* why );

		struct sources_t {
			Events*             m_events;
			const game_state_t* m_state;
			cvar_fn_t           m_cvar;
			run_command_fn_t    m_run;
			failed_fn_t         m_failed;  // may be null
			void*               m_context;
		};

		// whether a `map` now has to leave the map first.
		static bool needs_disconnect( const game_state_t& state ) noexcept;

		// writes "disconnect; map <arguments>". false when it doesn't fit, or an argument could end the
		// command early (a ';', a quote or a line break). the call then goes through as it was.
		static bool forward_line( const sdk::CCommand& command, char* out, std::size_t size ) noexcept;

		MapFromChallenge( );
		~MapFromChallenge( ) override;

		void install( ) override;

		// waits for the engine's console, then wraps `map` once.
		bool install( const sources_t& sources );
		void remove( ) override;

		// wraps `map`. false, having told m_failed why, when it can't.
		bool hook( sdk::ICvar* cvar );

		bool hooked( ) const noexcept {
			return m_map.installed( );
		}

		// how many calls left the map first.
		std::uint32_t forwarded( ) const noexcept {
			return m_forwarded;
		}

	private:
		void list_problem( const char* why );

		static MapFromChallenge* m_instance;
		static void              map( const sdk::CCommand& command );

		// whether this call was turned into the forwarded one.
		bool forward( const sdk::CCommand& command );

		void on_frame( const frame_event_t& event );
		void hook_failed( const char* why );

		sources_t     m_sources{ };
		CommandWrap   m_map;
		bool          m_forwarding{ };  // our own `disconnect; map` is on its way
		std::uint32_t m_forwarded{ };
	};

}

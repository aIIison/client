#pragma once

#include "console_commands.h"
#include "events.h"

namespace p2sr {

	// the game's own `noclip` flies wherever cheats are on, and a Solo Co-op run keeps them on for the robot switch. so
	// this wraps the command, and in Run mode only `noclip 0` goes through. game thread only.
	class NoclipGuard {
	public:
		struct sources_t {
			Events* m_events;
			void*   m_context;

			// the engine's console, or null while it can't be reached yet.
			sdk::ICvar* ( *m_cvar )( void* context );

			// whether the player may fly now; tells them when they may not.
			bool ( *m_allowed )( void* context );

			// why the command couldn't be wrapped, as one sentence.
			void ( *m_failed )( void* context, const char* why );
		};

		NoclipGuard( ) = default;
		~NoclipGuard( );
		NoclipGuard( const NoclipGuard& )            = delete;
		NoclipGuard& operator=( const NoclipGuard& ) = delete;

		// waits for the engine's console, then wraps `noclip` once.
		bool install( const sources_t& sources );
		void remove( );

		// wraps `noclip`. false, having told m_failed why, when it can't.
		bool hook( sdk::ICvar* cvar );

	private:
		static NoclipGuard*    m_instance;
		static void P2SR_CDECL noclip( const sdk::CCommand& command );

		void on_frame( const frame_event_t& event );

		sources_t   m_sources{ };
		CommandWrap m_noclip;
	};

}

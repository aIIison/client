#pragma once

#include "component.h"
#include "console_commands.h"
#include "events.h"

namespace p2sr {

	// the game's own `noclip` flies wherever cheats are on, and a Solo Co-op run keeps them on for the robot switch. so
	// this wraps the command, and in Run mode only `noclip 0` goes through. game thread only.
	class NoclipGuard : public SelfAdding< NoclipGuard, Component > {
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

		NoclipGuard( );
		~NoclipGuard( ) override;

		void install( ) override;

		// waits for the engine's console, then wraps `noclip` once.
		bool install( const sources_t& sources );
		void remove( ) override;

		// wraps `noclip`. false, having told m_failed why, when it can't.
		bool hook( sdk::ICvar* cvar );

	private:
		bool may_fly( ) const;
		void list_problem( const char* why );

		static NoclipGuard* m_instance;
		static void         noclip( const sdk::CCommand& command );

		void on_frame( const frame_event_t& event );

		sources_t   m_sources{ };
		CommandWrap m_noclip;
	};

}

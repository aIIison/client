#pragma once

#include "callback.h"
#include "component.h"
#include "console_commands.h"
#include "events.h"
#include "game_state.h"
#include "menu_start.h"

namespace p2sr {

	// the game's own `playdemo`, run while a map plays, stops the demo at once or ends the game: its server still runs
	// in that frame (docs/re/demo_playback.md). so this wraps the command, leaves the map first and plays the demo at
	// the menu. from the menu, and over another demo, it goes through unchanged. game thread only.
	class DemoFromMap : public SelfAdding< DemoFromMap, Component > {
	public:
		struct sources_t {
			Events*             m_events;
			const game_state_t* m_state;
			run_command_fn_t    m_run;
			void*               m_context;

			// the engine's console, or null while it can't be reached yet.
			sdk::ICvar* ( *m_cvar )( void* context );

			// why the command couldn't be wrapped, as one sentence.
			void ( *m_failed )( void* context, const char* why );
		};

		DemoFromMap( );
		~DemoFromMap( ) override;

		void install( ) override;

		// waits for the engine's console, then wraps `playdemo` once.
		bool install( const sources_t& sources );
		void remove( ) override;

		// wraps `playdemo`. false, having told m_failed why, when it can't.
		bool hook( sdk::ICvar* cvar );

	private:
		void list_problem( const char* why );

		static DemoFromMap* m_instance;
		static void         playdemo( const sdk::CCommand& command );

		// whether the map is being left for this call's demo.
		bool leave_for( const sdk::CCommand& command );

		void on_frame( const frame_event_t& event );

		// only while a demo waits for the menu.
		void on_leaving( const frame_event_t& event );

		sources_t   m_sources{ };
		CommandWrap m_playdemo;
		MenuStart   m_start;  // the demo that waits
	};

}

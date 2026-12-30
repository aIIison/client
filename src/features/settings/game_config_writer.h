#pragma once

#include "component.h"
#include "events.h"
#include "player_cvar.h"

// the game's config.cfg: when it is written, and what the client holds only for a while, which stays out of it.
namespace p2sr::settings {
	// written while the player isn't playing: in a menu or a pause once a change has settled, as it closes, and as a level
	// ends.
	class GameConfigWriter : public SelfAdding< GameConfigWriter, Component > {
	public:
		GameConfigWriter( );

		void install( ) override;

	private:
		void on_frame( const frame_event_t& event );
		void on_level_end( const level_end_event_t& );
		void on_client_shutdown( const client_shutdown_event_t& );

		// the cvars the client holds at another value than the player's now.
		void add_held_cvars( player_cvars_t& held );

		// when the config is looked at again.
		float m_wait{ };
		bool  m_resting{ };  // the player was in a menu or a pause
		bool  m_closing{ };  // and has just left it
	};
}

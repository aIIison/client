#pragma once

#include "engine/engine_server.h"
#include "events.h"
#include "feature.h"
#include "game_state.h"

namespace p2sr {

	// leave_without_partner (docs/re/coop.md, "A partner who is gone"): a host whose guest is gone goes to the menu, where
	// the coop lobby opens with Go on. the game's server asks for that, but the engine refuses a server's disconnect. and
	// the server waits 65 seconds for a guest who says nothing, also for one who left.
	class LostPartner : public Feature< LostPartner > {
	public:
		LostPartner( );

		void install( ) override;

		// the match session changed. partner: somebody else is in it.
		void session_changed( bool partner );

		void on_frame( const frame_event_t& event );

		// one frame: whether the host is alone in the level now, after a guest was in it.
		bool left_alone( const game_state_t& state, sdk::IVEngineServer& server ) noexcept;

	private:
		bool m_partner{ };  // in the session
		bool m_gone{ };     // left it, and the server doesn't know yet
		bool m_guest{ };    // connected to the server
	};

}

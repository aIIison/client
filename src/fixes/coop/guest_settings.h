#pragma once

#include "engine/engine_server.h"
#include "events.h"
#include "feature.h"
#include "game_state.h"

#include <cstdint>
#include <string>

namespace p2sr {

	// keep_guest_settings (docs/re/coop.md, "The guest's settings after many loads"): the host's server stores about
	// 1000 settings of a player in one connection and drops every later one. the guest's game sends all of its settings
	// again at each level, so after about 30 levels the host no longer heard its Restart or its other answers.
	class GuestSettings : public Feature< GuestSettings > {
	public:
		GuestSettings( );

		void install( ) override;

		// how often the count was set back, and the most it had.
		std::string detail( ) const override;

		void on_level_start( const level_start_event_t& event );

	private:
		std::uint32_t m_set_back{ };
		std::int32_t  m_most{ };
	};

	// sets the count of an online guest's settings back to 0, and returns what it was: 0 in any other game, and while
	// no guest is connected.
	std::int32_t set_back_guest_settings( const game_state_t& state, sdk::IVEngineServer& server ) noexcept;

}

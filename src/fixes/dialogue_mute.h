#pragma once

#include <cstddef>

namespace p2sr::dialogue_mute {

	// dialogue_mute (#1060): the mix groups the stock soundmixers.txt puts
	// the voice lines in (by their sound folders under vo/): the potato
	// (vo/glados/potatos), GLaDOS, the announcer, Wheatley, Cave Johnson
	// and the cores. The same six srconfigs' dialogue toggle turns down. The
	// engine's mixer mutes them while the row is on (engine/assets/mixgroup_mute.h);
	// a mod without one of them leaves that name unfound.
	inline constexpr const char* mixgroups[]{
	    "potatosVO",
	    "gladosVO",
	    "announcerVO",
	    "wheatleyVO",
	    "caveVO",
	    "coreVO",
	};
	inline constexpr std::size_t mixgroup_count{ sizeof( mixgroups ) / sizeof( mixgroups[ 0 ] ) };

}

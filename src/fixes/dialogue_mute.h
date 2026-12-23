#pragma once

#include <cstddef>

namespace p2sr::dialogue_mute {

	// the mix groups dialogue_mute silences: the ones the stock soundmixers.txt puts the voice lines in, by
	// their folders under vo/. they are the potato (vo/glados/potatos), GLaDOS, the announcer, Wheatley,
	// Cave Johnson and the cores. a mod without one of them leaves that name unfound.
	inline constexpr const char* mixgroups[]{
	    "potatosVO", "gladosVO", "announcerVO", "wheatleyVO", "caveVO", "coreVO",
	};

	inline constexpr std::size_t mixgroup_count{ sizeof( mixgroups ) / sizeof( mixgroups[ 0 ] ) };

}

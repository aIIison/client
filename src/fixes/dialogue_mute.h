#pragma once

#include "feature.h"

#include <cstddef>

namespace p2sr {

	// dialogue_mute (docs/re/dialogue_mute.md): the voice lines' mix groups, silenced where the engine mixes sound.
	class DialogueMute : public Feature< DialogueMute > {
	public:
		// the ones the stock soundmixers.txt puts the voice lines in, by their folders under vo/. they are the potato
		// (vo/glados/potatos), GLaDOS, the announcer, Wheatley, Cave Johnson and the cores. a mod without one of them
		// leaves that name unfound.
		static constexpr const char* mixgroups[]{ "potatosVO", "gladosVO", "announcerVO",
		                                          "wheatleyVO", "caveVO", "coreVO" };

		static constexpr std::size_t mixgroup_count{ sizeof( mixgroups ) / sizeof( mixgroups[ 0 ] ) };

		DialogueMute( );

		void install( ) override;
		void remove( ) override;
		void set_enabled( bool on ) override;
	};

}

#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

// makes coop demos play as evenly as they were played: over a network their packets come unevenly, and playback
// shows it (docs/re/demo_playback.md, "Coop demos play evenly", has the numbers). Ask even_demo( ) for the file
// to play: such a demo plays from a copy, and the recording itself never changes.
namespace p2sr::demos {
	// the packets are at the recording client's ticks, where they come in clumps: two on one tick, none on the
	// next. the server's ticks in them are even, so the packets play at the server's pace.

	// the joining player's recordings get a packet every three ticks or so, and their view moves in steps of its own
	// in between: its position at each packet is worked out again from its steps, and the packets stay.

	// does either to a coop demo (bytes). false, with the bytes as they were, for any other file.
	bool even_playback( std::uint8_t* bytes, std::size_t size );

	// the file to play for a demo: an even copy of a coop one in folder, else the demo itself (also when the copy
	// can't be written). reads and writes the whole file: once per demo played, never per frame.
	std::string even_demo( const std::string& path, const std::string& folder );
}

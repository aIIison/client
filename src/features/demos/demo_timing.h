#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

// coop demos play as evenly as they were played (#715). Over a network their
// packets hold two kinds of unevenness, and playback shows both
// (docs/re/demo_playback.md, "Coop demos play evenly", has the numbers):
//  - a packet is kept at the recording client's tick, where they come in
//    clumps: two on one tick, none on the next. the server's ticks in them
//    are even, so the packets play at the server's pace.
//  - the joining player's recordings get a packet every three ticks or so, and
//    their view moves in steps of its own in between. its position at each
//    packet is worked out again from its steps; the packets stay.
// Such a demo plays from a copy; the recording itself never changes.
namespace p2sr::demos {
	// evens out a coop demo (bytes). false, with the bytes as they were, for
	// any other file.
	bool even_playback( std::uint8_t* bytes, std::size_t size );

	// the file to play for a demo: an even copy of a coop one in folder, else
	// the demo itself (also when the copy can't be written). the two newest
	// copies stay, so that the one the game still reads is never written over.
	// reads and writes the whole file: once per demo played, never per frame.
	std::string even_demo( const std::string& path, const std::string& folder );
}

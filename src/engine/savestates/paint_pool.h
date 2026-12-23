#pragma once

namespace p2sr::sdk {
	class IThreadPool;
}

// the job pool the client draws paint blobs with (docs/re/savestates.md, "The paint blobs' threads"). the game destroys
// it at every level's end, and its threads with it: a load would bring back the pool, but not the threads, and the game
// would wait for its jobs for ever. so from the first savestate on there is one pool, which stays.
namespace p2sr::savestates::paint_pool {

	// where the game keeps it. false: not in this build.
	bool find( );

	// on the game thread, before a save: made if the game has none, and kept from now on. null when that fails.
	sdk::IThreadPool* hold( );

	// the pool being kept; null before the first savestate.
	sdk::IThreadPool* held( ) noexcept;

	// the game quits: it may go again.
	void release( );

}

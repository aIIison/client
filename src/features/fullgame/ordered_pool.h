#pragma once

#include <cstddef>

// a few jobs at once, finished in order: a Drive folder's files download side by side, and each is taken on the
// calling thread in the folder's order, so names, problems and progress come out the same as one at a time.
namespace p2sr::run_demos {
	// work( context, index ) on up to width threads; done( context, index ) on the calling thread, in index order. a
	// job starts only within width of the oldest one not done yet, so at most width results wait at once. either
	// returning false stops it, once the running jobs ended. true when every job was done.
	bool run_ordered( std::size_t count, std::size_t width,
	                  bool ( *work )( void* context, std::size_t index ),
	                  bool ( *done )( void* context, std::size_t index ), void* context );
}

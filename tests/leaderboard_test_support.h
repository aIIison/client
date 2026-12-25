#pragma once

#include "test_support.h"

#include <string>

// what the tests of the leaderboard and of the boards share.
namespace p2sr::tests {
	// one of the boards' recorded answers.
	inline std::string fixture( const char* name ) {
		return read_text( fixture_path( ( std::string{ "fixtures/leaderboard/" } + name ).c_str( ) ) );
	}
}

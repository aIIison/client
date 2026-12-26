#pragma once

#include "test_support.h"

#include <chrono>
#include <string>
#include <thread>

// what the tests of the leaderboard, of speedrun.com and of the boards share.
namespace p2sr::tests {
	// one of a site's recorded answers: "leaderboard" is the boards' site, "speedrun" speedrun.com (2026-12-19, cut to a
	// few runs).
	inline std::string fixture( const char* name, const char* site = "leaderboard" ) {
		return read_text( fixture_path( ( std::string{ "fixtures/" } + site + "/" + name ).c_str( ) ) );
	}

	// the game thread's view of a site: asks without blocking until the answer is in.
	template < typename site_t, typename result_t >
	bool wait_result( site_t& site, result_t& result ) {
		for( int attempt = 0; attempt < 500; ++attempt ) {
			if( site.take_result( result ) )
				return true;

			std::this_thread::sleep_for( std::chrono::milliseconds{ 10 } );
		}

		return false;
	}
}

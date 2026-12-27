#pragma once

#include <cstdint>
#include <string>

// when the startup film (os/splash.h) plays, and how loud. it always does for a player. it is over the game before the
// core and its Config are there, so the boot step reads the volume out of the settings file itself.
namespace p2sr::startup_film {
	inline constexpr const char*  volume_setting{ "startup_film_volume" };
	inline constexpr std::int32_t default_volume{ 70 };  // percent

	// from settings.ini's text: only what differs from the default is in it.
	std::int32_t read_volume( const std::string& settings );

	// test runs only (-p2sr_test): one that is about the film sets it to anything. the others start without the film.
	inline constexpr const char* test_variable{ "P2SR_STARTUP_FILM" };

	bool plays( bool test_mode );
}

#pragma once

#include <cstdint>
#include <string>

// when the startup film (os/splash.h) plays, and how loud. it always does for a player. it is over the game before the
// core, its Config and the engine are there, so the boot step reads the volume out of the files itself.
namespace p2sr::startup_film {
	inline constexpr const char*  volume_setting{ "startup_film_volume" };
	inline constexpr std::int32_t default_volume{ 70 };       // percent
	inline constexpr const char*  master_volume{ "volume" };  // the game's

	// what os::start_splash takes, in percent: the film's own volume on top of the game's master volume, which is 0 to 1.
	std::int32_t heard_volume( std::int32_t film, float master ) noexcept;

	// the same from the text of settings.ini and of the game's config.cfg. what isn't in them is at its default.
	std::int32_t read_volume( const std::string& settings, const std::string& game_config );

	// how loud the menu's sounds are in the film's question, in the same percent; 0 when they are switched off.
	std::int32_t read_menu_volume( const std::string& settings, const std::string& game_config );

	// test runs only (-p2sr_test): one that is about the film sets it to anything. the others start without the film.
	inline constexpr const char* test_variable{ "P2SR_STARTUP_FILM" };

	bool plays( bool test_mode );
}

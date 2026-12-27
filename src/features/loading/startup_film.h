#pragma once

#include <cstdint>
#include <string>

// what the player chose about the startup film (os/splash.h). it is over the game before the core and its Config are
// there, so the boot step reads its two settings out of the settings file itself.
namespace p2sr::startup_film {
	inline constexpr const char* toggle_setting{ "startup_film" };
	inline constexpr const char* volume_setting{ "startup_film_volume" };

	struct choice_t {
		bool         m_on{ true };
		std::int32_t m_volume{ 70 };  // percent
	};

	// from settings.ini's text: only what differs from the default is in it.
	choice_t read_choice( const std::string& settings );
}

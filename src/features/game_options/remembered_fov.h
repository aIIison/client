#pragma once

#include "config.h"

#include <cstddef>

// the field of view across game restarts (#249). cl_fov has no archive flag,
// so the game starts at 90 every launch, and the client never writes the
// game's config.cfg. instead it keeps the player's FOV in its own config, in
// a setting the Settings screen doesn't list (the Video page's Field of view
// row stays the one control), and the client sets it again on its first
// frame. Game thread only.
namespace p2sr::game_options {
	// the hidden setting; the '.' keeps it off the Settings screen.
	inline constexpr const char* remembered_fov_setting{ "game_options.fov" };

	// the FOVs worth keeping: the Video page row's range. 0 is "none".
	inline constexpr float remembered_fov_minimum{ 45.0f };
	inline constexpr float remembered_fov_maximum{ 140.0f };

	class RememberedFov {
	public:
		// registers the hidden setting; false when Config refused it.
		bool install( Config& config );
		void remove( ) noexcept;

		// the command that sets the remembered FOV again ("cl_fov 105"); false
		// when nothing is remembered.
		bool restore_command( char* line, std::size_t size ) const;

		// keeps fov when it is in range and differs from what is kept, and
		// saves the config then. false when nothing changed.
		bool remember( float fov );

		// the kept FOV; 0 for none.
		float remembered( ) const noexcept;

	private:
		Config*      m_config{ };
		setting_id_t m_setting{ invalid_setting };
	};
}

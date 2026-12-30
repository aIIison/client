#pragma once

#include <cstdint>
#include <string>
#include <vector>

// the sounds of the client's menus, which are the game's own, for the question in the film: read out of the game's
// archive, since no game runs yet.
namespace p2sr::splash {
	inline constexpr int menu_samples_per_second{ 44100 };

	// where they are, and how loud: from 0, for none, to 1.
	struct menu_sounds_t {
		std::string m_game_folder;
		float       m_volume{ };
	};

	// 16 bits, left and right in turns. empty when the game doesn't have it like that. sound: ui_sound_file( )'s name.
	std::vector< std::int16_t > read_menu_sound( const menu_sounds_t& menu, const std::string& sound );
}

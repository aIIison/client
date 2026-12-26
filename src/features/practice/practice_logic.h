#pragma once

#include "config.h"
#include "game_state.h"

#include <array>
#include <cstddef>
#include <cstdint>

// the practice tools' pure logic: bookmark slots and what leaving practice mode puts back. No engine and no
// allocation: the tests drive it directly.
namespace p2sr::practice {
	// a setting in the Practice section, its type still to come: practice_actions.cpp.
	setting_info_t practice_setting( const char* name, const char* label, const char* description );

	// -- bookmarks --

	inline constexpr std::size_t bookmark_slots{ 9 };

	// one saved spot: where, looking where, moving how fast, on which map.
	struct bookmark_t {
		bool     m_set;
		char     m_map[ max_map_name ];
		vector_t m_position;
		vector_t m_angles;
		vector_t m_velocity;
	};

	// slots 1 to bookmark_slots, as the player numbers them.
	class Bookmarks {
	public:
		// false for a slot out of range or no map.
		bool save( std::size_t slot, const char* map, const player_state_t& player ) noexcept;

		// the slot's bookmark when it was saved on map; null otherwise.
		const bookmark_t* find( std::size_t slot, const char* map ) const noexcept;

		void clear( ) noexcept {
			m_slots = { };
		}

	private:
		std::array< bookmark_t, bookmark_slots > m_slots{ };
	};

	// -- what leaving practice puts back --

	// the game's settings the tools change, as they were before the first change.
	class Restore {
	public:
		// called before a tool changes sv_cheats or host_timescale: keeps the
		// values from before the first change only.
		void remember( std::int32_t cheats, float timescale ) noexcept;

		// noclip is on, and has to go off.
		void set_noclip( bool on ) noexcept {
			m_noclip = on;
		}

		bool noclip( ) const noexcept {
			return m_noclip;
		}

		// the console commands that put everything back, in order (noclip
		// first: it needs cheats); returns their count and forgets.
		static constexpr std::size_t max_commands{ 3 };
		static constexpr std::size_t command_length{ 48 };
		std::size_t                  take_commands( char ( &out )[ max_commands ][ command_length ] ) noexcept;

	private:
		bool         m_saved{ };
		std::int32_t m_cheats{ };
		float        m_timescale{ 1.0f };
		bool         m_noclip{ };
	};

	// a bookmark or savestate slot from text: "1" to "9"; false for anything else.
	bool parse_slot( const char* text, std::size_t& slot ) noexcept;

	// a timescale from text: 0.1 to 10; false for anything else.
	bool parse_timescale( const char* text, float& value ) noexcept;
}

#pragma once

#include "feature_table.h"
#include "game_state.h"

#include <cstdint>
#include <string>

// the one-click restarts (#1019): instant savestates can only change at a
// start, so Restart for runs and Restart with instant savestates quit the
// game and have the boot step start it again. Where the player was goes in
// a resume file in the user data folder, which the next start reads once
// and deletes: the map or the client's menu screen, the mode, the chamber,
// whether that start has instant savestates and (#1226) where each player
// stood, so a switch into Practice puts them back there. A split screen
// game comes back as one on the same map with both players; an online
// coop session can't be resumed by one game alone, so it lands on a menu
// that says so. Portable, no state; the client does the rest.
namespace p2sr::game_restart {
	// in the user data folder.
	inline constexpr const char* file_name{ "restart.json" };

	// a resume file older than this is from a restart that never started:
	// a later start ignores it.
	inline constexpr std::int64_t max_age_seconds{ 600 };

	// what the coop state was.
	enum class coop_t : std::uint8_t {
		none,
		online,       // a coop session with another game
		splitscreen,  // two players in this game
	};

	// a player where the restart found them, as a bookmark keeps one.
	struct player_t {
		vector_t m_position{ };
		vector_t m_angles{ };
		vector_t m_velocity{ };
	};

	// split screen's two.
	inline constexpr std::size_t max_players{ 2 };

	struct resume_t {
		bool         m_instant{ };               // the next start installs instant savestates
		run_mode_t   m_mode{ run_mode_t::run };  // the mode the next start lands in
		std::string  m_map;                      // the map played; empty at the menu
		bool         m_challenge{ };             // that map ran in challenge mode
		std::string  m_screen;                   // at the menu: the client screen on top (its id), empty for the main menu
		std::string  m_chamber;                  // that screen's selected chamber or map, if any
		coop_t       m_coop{ coop_t::none };
		player_t     m_players[ max_players ]{ };
		std::size_t  m_player_count{ };  // players in m_players: none at the menu
		std::string  m_test_script;      // test mode only: the next start's -p2sr_test script
		std::int64_t m_written{ };       // unix time
	};

	std::string to_json( const resume_t& resume );

	// false for text that isn't a resume file.
	bool parse( const std::string& text, resume_t& out );

	// writes <folder>/restart.json; false when it couldn't.
	bool put( const std::string& folder, const resume_t& resume );

	// reads <folder>/restart.json and deletes it: it is used once. false when
	// there is none, it can't be read, or it is older than max_age_seconds
	// at now.
	bool take( const std::string& folder, std::int64_t now, resume_t& out );

	// what the new start does with a resume file.
	enum class action_t : std::uint8_t {
		main_menu,    // stay at the main menu
		open_screen,  // open m_screen, at m_chamber when it has one
		start_map,    // start m_map, in challenge mode when m_challenge, as split screen when m_coop says so
	};

	struct plan_t {
		action_t    m_action{ action_t::main_menu };
		bool        m_place{ };  // start_map: once the map runs, the players go back where they stood (Practice only)
		const char* m_note{ };   // what the player is told; null for nothing
	};

	// the screens a restart comes back to; any other is the main menu.
	bool resumable_screen( const std::string& screen ) noexcept;

	plan_t plan( const resume_t& resume ) noexcept;
}

#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// speedrun.com's answers for the client's fullgame categories, parsed (docs/recorded-partner-plan.md, part 2):
// no network or disk here.
namespace p2sr::speedrun {
	// Portal 2 on speedrun.com.
	inline constexpr const char* game_id{ "om1mw4d2" };
	inline constexpr const char* api_base{ "https://www.speedrun.com/api/v1" };

	// the runs of one page of a board. speedrun.com's leaderboard answer has no offset, so the next page is the
	// board asked again this much deeper.
	inline constexpr std::int32_t board_top{ 100 };

	// the setting with the player's name on speedrun.com; empty until they fill it in.
	inline constexpr const char* name_setting{ "speedrun_name" };

	// one runner: a speedrun.com user, or a guest known only by name.
	struct runner_t {
		std::string m_name;
		std::string m_user_id;  // empty for a guest
		std::string m_weblink;  // the user's page; empty for a guest
		bool        m_guest{ };
	};

	// one run: a coop run is one run with both runners.
	struct run_t {
		std::string                m_id;
		std::string                m_date;  // YYYY-MM-DD; empty when the run has none
		std::string                m_comment;
		std::int32_t               m_place{ };    // on its board; 0 when read on its own
		std::int64_t               m_time_ms{ };  // the primary time
		std::vector< runner_t >    m_runners;
		std::vector< std::string > m_videos;  // the video links, in order
	};

	// the speedrun.com board of a client fullgame category: its category and, for a subcategory, the variable
	// and value that pick it.
	struct board_key_t {
		const char* m_client;  // the client's category id (fullgame_categories.h)
		const char* m_category;
		const char* m_variable;  // null for none
		const char* m_value;
	};

	// a player's best run of one of the client's categories.
	struct personal_best_t {
		const board_key_t* m_board;
		std::int32_t       m_place;
		std::int64_t       m_time_ms;
	};

	// the board of a client category; null for one speedrun.com has no fullgame board for (chapters and courses
	// are level boards).
	const board_key_t* board_key( const char* client_category ) noexcept;

	// whether text can be a speedrun.com id: 1 to 16 letters and digits.
	bool valid_id( const char* text ) noexcept;

	// whether text can be a player's name there: up to 32 letters, digits, '_', '-' and '.'.
	bool valid_user_name( const char* text ) noexcept;

	// the request URLs; empty for an unknown category or a bad id. top is the places asked for, from the first.
	std::string board_url( const char* client_category, std::int32_t top = board_top );
	std::string run_url( const char* run_id );
	std::string personal_bests_url( const char* user_name );

	// a board answer (/leaderboards/...?embed=players) and a run answer (/runs/<id>?embed=players). false when
	// the body isn't one.
	bool parse_board( const char* text, std::size_t size, std::vector< run_t >& runs );
	bool parse_run( const char* text, std::size_t size, run_t& run );

	// a player's personal bests (/users/<name>/personal-bests): the fastest in each of the client's categories, in the
	// order of the client's list. runs of anything else are left out.
	bool parse_personal_bests( const char* text, std::size_t size, std::vector< personal_best_t >& bests );
}

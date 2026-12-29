#pragma once

#include <cstdint>

// which level of the run a session plays, and which comes next: the session's decisions, without the game.
namespace p2sr::partner_session {
	struct start_point_t;

	inline constexpr const char* hub_map{ "mp_coop_lobby_3" };

	// the hub as Course 5 is about to open, and its reload, which skips that course's reveal.
	inline constexpr std::int32_t last_visit{ 5 };
	inline constexpr std::int32_t skip_visit{ 6 };

	// a segment's level: the visit is 0 outside the hub.
	struct run_level_t {
		const char*  m_map{ };
		std::int32_t m_visit{ };

		bool hub( ) const noexcept {
			return m_visit > 0;
		}
	};

	enum class loaded_t : std::uint8_t {
		again,    // the level it is in: a restart
		another,  // the next level, or one the player picked
		over,     // no level of the run: the session ends
	};

	class RunPlan {
	public:
		// one in a course plays that course alone, one at the Calibration Course the whole run.
		void start( const start_point_t& from ) noexcept;

		// the game loaded a map. a pick in another course goes on as if the session had started there.
		loaded_t loaded( const char* map ) noexcept;

		// the level it is in; no map before the first load.
		const run_level_t& level( ) const noexcept {
			return m_level;
		}

		// the one the game loads next when nobody picks; no map at the session's end.
		run_level_t next( ) const noexcept;

		// how many courses the run has finished as it is in the hub.
		std::int32_t finished_courses( ) const noexcept;

	private:
		loaded_t hub_loaded( ) noexcept;

		run_level_t  m_level;
		std::uint8_t m_course{ };  // of the level, or of the one before the hub; 0 for the Calibration Course
		bool         m_whole{ };
	};
}

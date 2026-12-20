#pragma once

#include "config.h"
#include "feature_table.h"

#include <cstddef>

// Settings rows that set game cvars the player usually sets in a config
// (#1059): Slow walk with its speed (cl_forwardspeed, cl_backspeed and
// cl_sidespeed together; on while its key on Controls is held, #1268),
// Fullbright with its brightness (mat_ambient_light_r, _g and _b together)
// and, as the feature row Funnel into portals, the game's
// sv_player_funnel_into_portals. A row changes the game's value only
// while it differs from the default; turned off, or when the game quits, the
// value the game had before comes back, so the game's config.cfg never keeps
// it. They are set again after the game ran its config and at every level
// start. Game thread only.
namespace p2sr::game_options {
	// what the rows need of the game: a cvar's value and a console command.
	struct cvar_sources_t {
		void* m_context;
		bool ( *m_read )( void* context, const char* name, float& value );
		bool ( *m_command )( void* context, const char* command );
	};

	// the rules' limit and the game's own speed: slow walk can only go slower.
	inline constexpr int   slow_walk_normal{ 175 };
	inline constexpr int   slow_walk_default{ 84 };
	inline constexpr float fullbright_default{ 0.05f };

	// whether Run mode lets the funnel row act (#1212): a challenge mode run
	// may switch the funnel off, by the maintainer's ruling; a fullgame run
	// keeps the game's funnel, as the rules have it.
	constexpr bool funnel_run_allowed( bool challenge_mode ) noexcept {
		return challenge_mode;
	}

	// whether the player funnel goes off: the row says off, in Practice mode
	// or a challenge mode run. A fullgame run keeps the game's funnel,
	// whatever a row, a condition or a bind says.
	constexpr bool funnel_off( int row_value, run_mode_t mode, bool challenge_mode ) noexcept {
		return row_value == 0 && ( mode == run_mode_t::practice || funnel_run_allowed( challenge_mode ) );
	}

	class CvarRows {
	public:
		static constexpr const char* slow_walk_setting  = "slow_walk";
		static constexpr const char* slow_speed_setting = "slow_walk_speed";
		static constexpr const char* fullbright_setting = "fullbright";
		static constexpr const char* brightness_setting = "fullbright_brightness";

		// the client sections the rows show under, on Controls and on Video. a
		// client section joins a game section only when it is the page's last, so
		// these are their own, after the game's.
		static constexpr const char* movement_section   = "Movement";
		static constexpr const char* fullbright_section = "Quality";

		CvarRows( ) = default;
		~CvarRows( );
		CvarRows( const CvarRows& )            = delete;
		CvarRows& operator=( const CvarRows& ) = delete;

		// adds the four settings and follows their changes. Nothing is sent
		// to the game before set_ready. false when the config refused one.
		bool install( Config& config, const cvar_sources_t& sources );
		void remove( ) noexcept;

		// the game ran its config: the rows act from now on, and set what
		// they hold. The values the game has now are the player's own.
		void set_ready( );

		// a level started: what the rows hold is set again.
		void level_started( );

		// the funnel goes off (funnel_off) or back to the game's.
		void set_funnel_off( bool off );

		// the game quits: the player's own values come back.
		void restore( );

		// whether a cvar is set by a row right now.
		bool applied( const char* cvar ) const noexcept;

	private:
		struct group_t {
			const char* m_cvars[ 3 ];
			std::size_t m_count;
			float       m_stock;  // the game's own, when its value can't be read
			float       m_saved[ 3 ];
			float       m_sent;  // what the rows set last
			bool        m_applied;
		};

		static void on_change( void* context, setting_id_t setting );
		void        refresh( bool again );
		void        update( group_t& group, bool wanted, float value, bool again );
		void        send( const char* cvar, float value );

		Config*        m_config{ };
		cvar_sources_t m_sources{ };
		setting_id_t   m_slow_walk{ invalid_setting };
		setting_id_t   m_slow_speed{ invalid_setting };
		setting_id_t   m_fullbright{ invalid_setting };
		setting_id_t   m_brightness{ invalid_setting };
		bool           m_funnel_off{ };
		bool           m_ready{ };
		bool           m_installed{ };
		group_t        m_walk{ { "cl_forwardspeed", "cl_backspeed", "cl_sidespeed" }, 3, 175.0f, { }, 0.0f, false };
		group_t        m_light{ { "mat_ambient_light_r", "mat_ambient_light_g", "mat_ambient_light_b" }, 3, 0.0f, { }, 0.0f, false };
		group_t        m_funnel{ { "sv_player_funnel_into_portals" }, 1, 1.0f, { }, 0.0f, false };
	};
}

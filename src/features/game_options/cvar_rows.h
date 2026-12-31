#pragma once

#include "component.h"
#include "config.h"
#include "events.h"
#include "feature_table.h"
#include "player_size.h"

#include <cstddef>
#include <cstdint>

// Settings rows that set game cvars the player usually sets in a config: Slow walk, Fullbright and Funnel into
// portals. the value from before comes back when a row is at its default again and when the game quits, so config.cfg
// never keeps it. game thread only.
namespace p2sr {
	class Report;
}

namespace p2sr::game_options {
	// what the rows need of the game: a cvar's value and a console command.
	struct cvar_sources_t {
		void* m_context;
		bool ( *m_read )( void* context, const char* name, float& value );
		bool ( *m_command )( void* context, const char* command );
	};

	inline constexpr int   slow_walk_default{ 84 };
	inline constexpr float fullbright_default{ 0.05f };

	// whether Run mode lets the funnel row act: a challenge mode run may switch the funnel off, by the
	// maintainer's ruling; a fullgame run keeps the game's funnel, as the rules have it.
	constexpr bool funnel_run_allowed( bool challenge_mode ) noexcept {
		return challenge_mode;
	}

	// what the client does with the player funnel.
	enum class funnel_t : std::uint8_t {
		untouched,  // the player's own value
		forced_off,
		kept_on,
	};

	// the row decides in Practice mode and a challenge mode run. a fullgame run has the game's funnel, whatever a row, a
	// condition, a bind or the player's own value says.
	constexpr funnel_t funnel_now( int row_value, run_mode_t mode, bool challenge_mode ) noexcept {
		if( mode == run_mode_t::run && !funnel_run_allowed( challenge_mode ) )
			return funnel_t::kept_on;

		return row_value == 0 ? funnel_t::forced_off : funnel_t::untouched;
	}

	class CvarRows : public SelfAdding< CvarRows, Component > {
	public:
		static constexpr const char* slow_walk_setting  = "slow_walk";
		static constexpr const char* slow_speed_setting = "slow_walk_speed";
		static constexpr const char* fullbright_setting = "fullbright";
		static constexpr const char* brightness_setting = "fullbright_brightness";

		// the client sections the rows show under, on Keys & mouse and on Video. a client section joins a game
		// section only when it is the page's last, so these are their own, after the game's.
		static constexpr const char* movement_section   = "Movement";
		static constexpr const char* fullbright_section = "Quality";

		CvarRows( );
		~CvarRows( ) override;

		void install( ) override;
		void first_frame( ) override;  // set_ready: the game has run its config

		// adds the four settings and follows their changes. Nothing is sent
		// to the game before set_ready. false when the config refused one.
		bool install( Config& config, const cvar_sources_t& sources );
		void remove( ) noexcept override;

		// the game ran its config: the rows act from now on, and set what
		// they hold. The values the game has now are the player's own.
		void set_ready( );

		// a level started: what the rows hold is set again.
		void on_level_start( const level_start_event_t& );

		// the funnel goes off, on, or back to the player's own value (funnel_now).
		void set_funnel( funnel_t funnel );

		funnel_t funnel( ) const noexcept {
			return m_funnel_now;
		}

		// the row's cvars go back to the player's own values. as the game quits these commands don't run any
		// more, which is fine: none of the cvars is archived (docs/re/loads.md, "The config writer").
		void restore( );

		// slow_walk, fullbright: what they set in the game now.
		void report( Report& report ) const override;

	private:
		// one row's cvars.
		struct group_t {
			const char* m_cvars[ 3 ];
			std::size_t m_count;
			float       m_stock;  // the game's own, when its value can't be read

			float m_saved[ 3 ];
			float m_sent;  // what the rows set last
			bool  m_applied;
		};

		void on_change( setting_id_t setting );
		bool own( setting_id_t setting ) const noexcept;

		// every row's cvars: set while the row differs from the default, the player's own value back
		// otherwise. again: set what the rows hold once more, as the game may have changed it.
		void refresh( bool again );
		void update( group_t& group, bool wanted, float value, bool again );
		void read_saved( group_t& group ) const;
		void send( const char* cvar, float value );

		Config*        m_config{ };
		cvar_sources_t m_sources{ };
		setting_id_t   m_slow_walk{ invalid_setting };
		setting_id_t   m_slow_speed{ invalid_setting };
		setting_id_t   m_fullbright{ invalid_setting };
		setting_id_t   m_brightness{ invalid_setting };

		funnel_t m_funnel_now{ };
		bool     m_ready{ };
		bool     m_installed{ };

		// the rows' groups.

		group_t m_walk{ { "cl_forwardspeed", "cl_backspeed", "cl_sidespeed" }, 3, walk_speed, { }, 0.0f, false };
		group_t m_light{
		    { "mat_ambient_light_r", "mat_ambient_light_g", "mat_ambient_light_b" }, 3, 0.0f, { }, 0.0f, false };
		group_t m_funnel{ { "sv_player_funnel_into_portals" }, 1, 1.0f, { }, 0.0f, false };
	};
}

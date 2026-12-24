#pragma once

#include "assets/mixer_mute.h"

#include <cstdint>

namespace p2sr {

	class DemoPlayer;
	struct ConVar;

	// why the client rushes the game forward by itself.
	enum class rush_t : std::uint8_t {
		run_start,  // the wait for a run's start
		takeover,   // the way to a takeover's point
		demo_skip,  // a playing demo goes to another tick
	};

	// how a run's start is waited for.
	struct run_wait_t {
		bool m_held{ };    // the level's start is held back, behind the loading screen
		bool m_waits{ };   // a run is still to start
		bool m_rushes{ };  // the wait goes by faster
	};

	// the client rushes the game: at ten times the speed, which a demo's skip doesn't need, and without its sound. the
	// reasons can overlap, and each ends by itself. a speed the player picked isn't one. the bridge owns it; game
	// thread only.
	class Rush {
	public:
		static constexpr float speed{ 10.0f };

		// false when the game's sound can't be muted: then a rush is heard.
		bool install( const Module& engine, const game::engine_signatures_t& signatures );

		// host_timescale and sv_cheats; without either only demos are rushed.
		void connect( ConVar* timescale, ConVar* cheats ) noexcept;

		// ends them all, at once.
		void remove( );

		void set( rush_t reason, bool rushes );

		// each server frame, and at a level's end. what is left of a wait goes by at the game's own speed, or a frame
		// would run past the start; behind the loading screen it stays silent.
		void wait_for_run( const run_wait_t& wait );

		bool goes( rush_t reason ) const noexcept {
			return ( m_reasons & bit( reason ) ) != 0;
		}

		// each frame: ends a demo's skip once it is there.
		void frame( const DemoPlayer& demo_player );

		// the fixes mute dialogue_mute's groups with it.
		MixerMute& mixer_mute( ) noexcept {
			return m_mute;
		}

	private:
		static constexpr std::uint8_t bit( rush_t reason ) noexcept {
			return static_cast< std::uint8_t >( 1u << static_cast< unsigned >( reason ) );
		}

		// as the reasons there are need it.
		void follow_speed( ) noexcept;
		void change_speed( bool fast ) noexcept;

		ConVar*      m_timescale{ };
		ConVar*      m_cheats{ };
		float        m_speed_before{ 1.0f };
		bool         m_fast{ };
		run_wait_t   m_wait;
		std::uint8_t m_reasons{ };
		MixerMute    m_mute;
	};

}

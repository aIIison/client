#pragma once

#include "assets/mixer_mute.h"

#include <cstdint>

namespace p2sr {
	class Report;

	class DemoPlayer;
	namespace sdk {
		struct ConVar;
	}

	// why the client rushes the game forward by itself.
	enum class rush_t : std::uint8_t {
		run_start,  // the wait for a run's start
		takeover,   // the way to a takeover's point
		demo_skip,  // a playing demo goes to another tick
	};

	// the game's variables that decide how far it goes in a frame.
	struct speed_variables_t {
		sdk::ConVar* m_timescale{ };  // host_timescale, the speed the player picked
		sdk::ConVar* m_frame{ };      // host_framerate: the seconds of every frame, however long it takes; 0 for its own
		sdk::ConVar* m_cheats{ };     // sv_cheats, without which the engine heeds neither
	};

	// how a run's start is waited for.
	struct run_wait_t {
		bool m_held{ };    // the level's start is held back, behind the loading screen
		bool m_waits{ };   // a run is still to start
		bool m_rushes{ };  // the wait goes by faster
	};

	// the client rushes the game: each frame runs many ticks, which a demo's skip doesn't need, and without its sound.
	// load_uncap lifts the frame cap meanwhile. the reasons can overlap, and each ends by itself. a speed the player picked
	// isn't one. the bridge owns it; game thread only.
	class Rush {
	public:
		// the ticks of a rushed frame: at 60 frames a second the game runs ten times as fast.
		static constexpr std::int32_t frame_ticks{ 10 };

		// false when the game's sound can't be muted: then a rush is heard. sound may be null.
		bool install( sdk::IEngineSound* sound );

		// without one of them only demos are rushed.
		void connect( const speed_variables_t& variables ) noexcept;

		// ends them all, at once.
		void remove( );

		void report( Report& report ) const;

		void set( rush_t reason, bool rushes );

		// each server frame, and at a level's end. what is left of a wait goes by frame by frame, or one would run past
		// the start; behind the loading screen it stays silent.
		void wait_for_run( const run_wait_t& wait );

		// the coming frame runs at most that many ticks, however long it takes, and with 0 the game stands still: a
		// held start comes exactly to its tick. asked for anew each frame.
		void step( std::int32_t ticks, float interval ) noexcept;

		bool goes( rush_t reason ) const noexcept {
			return ( m_reasons & bit( reason ) ) != 0;
		}

		// the frames run many ticks now. a held start's don't count: it is a load.
		bool hurries( ) const noexcept;

		// the seconds every frame counts as now, however long it takes; 0 while each counts its own.
		float fixed_step( ) const noexcept {
			return m_frame;
		}

		// each frame, first: ends a demo's skip once it is there, and the last frame's step.
		void frame( const DemoPlayer& demo_player );

		// the fixes mute dialogue_mute's groups with it.
		MixerMute& mixer_mute( ) noexcept {
			return m_mute;
		}

	private:
		static constexpr std::uint8_t bit( rush_t reason ) noexcept {
			return static_cast< std::uint8_t >( 1u << static_cast< unsigned >( reason ) );
		}

		// what the coming frame counts: its step, or as the reasons there are need it.
		void  follow_speed( ) noexcept;
		float seconds_of( std::int32_t ticks, float interval ) const noexcept;
		void  change_frame( float seconds ) noexcept;

		bool connected( ) const noexcept {
			return m_variables.m_timescale && m_variables.m_frame && m_variables.m_cheats;
		}

		speed_variables_t m_variables;
		float             m_frame_before{ };
		float             m_frame{ };  // the seconds each frame counts now; 0 for its own
		float             m_step{ };   // the seconds the coming one was told to; 0 when it wasn't
		run_wait_t        m_wait;
		std::uint8_t      m_reasons{ };
		MixerMute         m_mute;
	};

}

#pragma once

#include "events.h"

#include <cstdint>

// watching a demo from a screen and coming back to it: plays the demo, waits
// while it plays, and calls the screen back once the game is at its menu
// again, a frame after the main menu opened there, so the screen sits above
// it. The Demos screen and the challenge mode browser (its PB demo and
// board runs) each keep one. It listens to frames only while it waits.
// Everything on the game thread.
namespace p2sr::boards {
	class DemoWatch {
	public:
		// the frames a played demo may take to start before the wait gives
		// up and the screen comes back (loads don't count).
		static constexpr std::int32_t start_frames = 300;

		struct sources_t {
			Events* m_events;  // null: the demo plays, and nothing comes back after it
			// play the demo file (an absolute path); title names it for the
			// playback controls, and may be null.
			bool ( *m_play )( void* context, const char* path, const char* title );
			// the demo ended and the game is at its menu: show the screen again.
			void ( *m_back )( void* context );
			void* m_context;
		};

		DemoWatch( ) = default;
		~DemoWatch( );
		DemoWatch( const DemoWatch& )            = delete;
		DemoWatch& operator=( const DemoWatch& ) = delete;

		void install( const sources_t& sources ) noexcept;
		void remove( );

		// false when it didn't play; then nothing waits.
		bool play( const char* path, const char* title );

		// another demo takes over from the one that plays: the wait starts anew.
		void keep( ) noexcept;

		// stops waiting; the screen doesn't come back by itself.
		void cancel( );

		// a demo played from here hasn't ended yet.
		bool waiting( ) const noexcept {
			return m_waiting;
		}

	private:
		static void on_frame( void* context, const frame_event_t& event );

		sources_t    m_sources{ };
		bool         m_waiting{ };
		bool         m_played{ };   // its playback was seen
		bool         m_at_menu{ };  // the last frame was at the menu
		std::int32_t m_idle_frames{ };
	};
}

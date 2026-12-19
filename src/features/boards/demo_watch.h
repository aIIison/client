#pragma once

#include "events.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// watching a demo from a screen and coming back to it: plays the demo, waits
// while it plays, and calls the screen back once the game is at its menu
// again, a frame after the main menu opened there, so the screen sits above
// it. The Demos screen and the challenge mode browser (its PB demo and
// board runs) each keep one. A list of demos (a fullgame run's, one per
// level, #1422) plays as one watch: each demo that plays to its end starts
// the next, and the screen comes back after the last, or as soon as the
// player leaves one before its end. It listens to frames only while it
// waits. Everything on the game thread.
namespace p2sr::boards {
	class DemoWatch {
	public:
		// the frames a played demo may take to start before the wait gives
		// up and the screen comes back (loads don't count).
		static constexpr std::int32_t start_frames = 300;

		// a list's demo that stopped this close to its end (in ticks) played
		// to its end: the last frame of playback sees a tick a few before its
		// last.
		static constexpr std::int32_t end_slack = 60;

		struct sources_t {
			Events* m_events;  // null: the demo plays, and nothing comes back after it
			// play the demo file (an absolute path); title names it for the
			// playback controls, and may be null.
			bool ( *m_play )( void* context, const char* path, const char* title );
			// the demo ended and the game is at its menu: show the screen again.
			void ( *m_back )( void* context );
			void* m_context;
			// the demo player's tick: where the demo is, seeks and skipped
			// starts included. null: a list's demo that stops ends the list.
			std::int32_t ( *m_demo_tick )( void* context ){ };
		};

		DemoWatch( ) = default;
		~DemoWatch( );
		DemoWatch( const DemoWatch& )            = delete;
		DemoWatch& operator=( const DemoWatch& ) = delete;

		void install( const sources_t& sources ) noexcept;
		void remove( );

		// false when it didn't play; then nothing waits.
		bool play( const char* path, const char* title );

		// plays paths one after another, from the first that plays; title
		// names the list for the playback controls ("<title> 2/3"). false
		// when none played.
		bool play_list( const std::vector< std::string >& paths, const char* title );

		// the list's demo that plays (from 0) and how many it has; 0 and 0
		// for a single demo.
		std::size_t list_index( ) const noexcept {
			return m_list.empty( ) ? 0 : m_index;
		}
		std::size_t list_size( ) const noexcept {
			return m_list.size( );
		}

		// a list's run time in demo ticks (#1478): the demos before the one
		// that plays, each by its length, and that one's ticks played so far,
		// never past its length.
		std::int32_t carried_ticks( ) const noexcept {
			return m_carried;
		}
		std::int32_t list_ticks( ) const noexcept;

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

		// plays the list's demos from index on until one plays; false when
		// none did.
		bool play_from( std::size_t index );
		bool listen( );

		// whether the demo that stopped played to its end, rather than the
		// player leaving it.
		bool played_out( ) const noexcept;

		sources_t    m_sources{ };
		bool         m_waiting{ };
		bool         m_played{ };   // its playback was seen
		bool         m_at_menu{ };  // the last frame was at the menu
		std::int32_t m_idle_frames{ };

		// a list: its demos, its title, the one that plays, that one's length
		// and the last tick of it that played.
		std::vector< std::string > m_list;
		std::string                m_title;
		std::size_t                m_index{ };
		std::int32_t               m_ticks{ };  // 0: not known
		std::int32_t               m_last_tick{ };
		std::int32_t               m_carried{ };  // the lengths of the demos before it
	};
}

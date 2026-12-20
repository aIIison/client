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
// level, #1422) plays as one watch: each demo that plays to its own end
// starts the next, and the screen comes back after the last, or as soon as
// the player leaves one in any way (#1475). It listens to frames only while it
// waits. Everything on the game thread.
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
			// how many demos played to their stop frame (EngineBridge::
			// demo_ends): a list's demo goes on to the next only when this
			// moved while it played; any other stop is the player leaving.
			// null: a list's demo that stops ends the list.
			std::uint32_t ( *m_demo_ends )( void* context ){ };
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

		// the player picks the list's demo index (Previous, Next, the map
		// selector, #1486): its own intent, neither the engine's end nor
		// leaving. the demo it replaces stops without moving the list on or
		// ending it, and list_index turns to index once that demo is gone.
		// false when no list plays or index didn't play.
		bool jump( std::size_t index );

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
		bool          play_from( std::size_t index );
		bool          play_at( std::size_t index );
		std::uint32_t demo_ends( ) const {
			return m_sources.m_demo_ends ? m_sources.m_demo_ends( m_sources.m_context ) : 0;
		}
		bool listen( );

		sources_t    m_sources{ };
		bool         m_waiting{ };
		bool         m_played{ };   // its playback was seen
		bool         m_at_menu{ };  // the last frame was at the menu
		std::int32_t m_idle_frames{ };

		// a list: its demos, its title, the one that plays and the demo ends
		// counted when it started.
		std::vector< std::string > m_list;
		std::string                m_title;
		std::size_t                m_index{ };
		std::uint32_t              m_ends{ };
		std::size_t                m_jump{ no_jump };  // the demo jumped to, while the one before still plays

		static constexpr std::size_t no_jump = static_cast< std::size_t >( -1 );
	};
}

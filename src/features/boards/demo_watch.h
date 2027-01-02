#pragma once

#include "events.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// plays a demo from a screen and calls the screen back a frame after the game reached its menu again. a list of demos
// (a fullgame run's, one per level) plays as one watch: each that plays to its own end starts the next. it listens to
// frames only while it waits. game thread only.
namespace p2sr {
	class Client;
	class EngineBridge;
}

namespace p2sr::boards {
	// what a screen says about a demo that didn't play.
	const char* play_problem_text( const EngineBridge& game );

	class DemoWatch {
	public:
		// the frames a played demo may take to start before the wait gives
		// up and the screen comes back (loads don't count).
		static constexpr std::int32_t start_frames = 300;

		DemoWatch( )                             = default;
		DemoWatch( const DemoWatch& )            = delete;
		DemoWatch& operator=( const DemoWatch& ) = delete;

		// back( context ) shows the screen again, once the demo ended and the game is at its menu.
		void install( Client& client, void ( *back )( void* context ), void* context );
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

		// the player picks the list's demo index (Previous, Next, the map selector). the demo it replaces neither
		// moves the list on nor ends it, and list_index turns to index once that demo is gone. false when no list
		// plays or index didn't play.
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
		void on_frame( const frame_event_t& event );
		bool next_in_list( );

		// plays the list's demos from index on until one plays; false when
		// none did.
		bool play_from( std::size_t index );
		bool play_at( std::size_t index );
		void listen( );

		Client* m_client{ };
		void ( *m_back )( void* context ){ };
		void* m_context{ };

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

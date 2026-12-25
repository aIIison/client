#pragma once

#include "events.h"

// the way back to a screen after a map that was started from it: once the map is left, the screen opens over the main
// menu. it listens only while it waits. game thread only.
namespace p2sr {
	class ReturnWatch {
	public:
		using back_fn_t = void ( * )( void* context );

		ReturnWatch( ) = default;
		~ReturnWatch( );
		ReturnWatch( const ReturnWatch& )            = delete;
		ReturnWatch& operator=( const ReturnWatch& ) = delete;

		// right after the map was told to end. back is called a frame after the game reached its menu, as the main menu
		// opens on that first frame; another map ends the wait. false without events.
		bool wait( Events* events, back_fn_t back, void* context );
		void cancel( );

	private:
		void on_frame( const frame_event_t& event );

		Events*   m_events{ };  // null while nothing waits
		back_fn_t m_back{ };
		void*     m_context{ };
		bool      m_at_menu{ };  // the last frame was at the menu
		bool      m_left{ };     // the map was left since
	};
}

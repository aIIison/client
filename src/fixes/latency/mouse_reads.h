#pragma once

#include "events.h"
#include "feature.h"
#include "raw_mouse.h"

#include <string>

namespace p2sr {

	// the game's reads of the mouse (platform/raw_mouse.h), for the thread's row below and for the viewsnaps' count
	// divider, which works without the thread too.
	class MouseReads : public SelfAdding< MouseReads, Component > {
	public:
		MouseReads( );

		void        install( ) override;
		void        remove( ) override;
		std::string status( ) const override;  // the count divider's

		void on_map_loaded( const map_loaded_event_t& event );
		void on_level_start( const level_start_event_t& event );

		RawMouse& mouse( ) noexcept {
			return m_mouse;
		}

	private:
		RawMouse m_mouse;
	};

	// raw_mouse_thread: reads the mouse on a thread of its own.
	class RawMouseThread : public Feature< RawMouseThread > {
	public:
		RawMouseThread( );

		void install( ) override;
		void set_enabled( bool on ) override;

		std::string detail( ) const override;
		void        report( Report& report ) const override;
	};

}

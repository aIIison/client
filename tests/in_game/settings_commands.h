#pragma once

#include "component.h"
#include "events.h"

// the game tests' commands that choose a setting's value, and that leave the crosshair's rows free in a map.
namespace p2sr::settings {
	class SettingsCommands : public SelfAdding< SettingsCommands, Component > {
	public:
		SettingsCommands( );

		void install( ) override;
		void first_frame( ) override;

		// p2sr_test_crosshair_lock: free at once and for as long as it stays off. on, it locks with the next map.
		void set_crosshair_lock( bool locks );

	private:
		void on_frame( const frame_event_t& );
		void free_crosshair( );

		bool m_crosshair_locks{ true };
	};
}

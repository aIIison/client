#pragma once

#include "events.h"
#include "feature.h"

// the switch over Settings, and how the rest of the client opens it.
namespace p2sr::settings {
	class OpenSettings : public Feature< OpenSettings > {
	public:
		OpenSettings( );

		void install( ) override;
		void follow( ) override;

		// over the main menu its picture stays. in a map the game shows behind Settings.
		bool open( );

		// at the row with that label, as the search finds it.
		bool open_row( const char* label );

		// a match of Settings' search whose row is set on another screen: that screen, for a section one has. false when
		// nothing opened.
		bool open_elsewhere( const char* section );

	private:
		void preload_pages( const frame_event_t& );
	};
}

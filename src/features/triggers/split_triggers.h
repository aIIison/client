#pragma once

#include "events.h"
#include "feature.h"
#include "triggers.h"

#include <string>

namespace p2sr::triggers {
	// the triggers row: the set of the map loaded splits the challenge mode timer. a set is the player's own file, else
	// the shipped one (docs/triggers.md).
	class SplitTriggers : public Feature< SplitTriggers > {
	public:
		SplitTriggers( );

		void        install( ) override;
		void        remove( ) override;
		void        set_enabled( bool enabled ) override;
		std::string status( ) const override;
		void        report( Report& report ) const override;

		// the player's set changed on the disk: it is read at once, for the next attempt.
		void reload( );

		Matcher& matcher( ) noexcept {
			return m_matcher;
		}

	private:
		void on_map_loaded( const map_loaded_event_t& event );
		void load( const char* map );

		Matcher m_matcher;
	};
}

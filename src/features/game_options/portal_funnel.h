#pragma once

#include "cvar_rows.h"
#include "events.h"
#include "feature.h"

namespace p2sr::game_options {
	// the game's own help into a portal, which the player may switch off (CvarRows::set_funnel). it is the game's
	// cvar, so it works wherever the rows do.
	class PortalFunnel : public Feature< PortalFunnel > {
	public:
		PortalFunnel( );

		void install( ) override;
		void follow( ) override;
		void report( Report& report ) const override;

		// in Run mode a challenge mode run may switch it, and so may the menu, where it waits for the map. a fullgame
		// run can't.
		bool run_allowed( ) const;

	private:
		// they may change challenge mode, on which it depends.
		void on_map_loaded( const map_loaded_event_t& event );
		void on_level_start( const level_start_event_t& event );
	};
}

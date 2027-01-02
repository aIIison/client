#pragma once

#include "component.h"
#include "events.h"
#include "menu_start.h"
#include "store.h"

#include <string>

// starting a map for the player: the menus' Play and Continue, a run's first map, a restart of one. challenge mode comes
// on with its level, and goes with the next map.
namespace p2sr::map_start {
	// it hears a map load and a level start before the fullgame timer does.
	class MapStart : public SelfAdding< MapStart, Component > {
	public:
		MapStart( );

		void install( ) override;

		// starts an official map, in challenge mode or not, or a workshop map on this PC, "workshop/<number>/<file>".
		// false for any other map, for challenge on a map without that mode, or before the engine is up.
		bool start_map( const char* map, bool challenge );

		// a chamber in challenge mode: the menu's Continue, the CM browser's Play. in Run mode the pre-run check may hold it
		// first.
		bool play_chamber( const char* map );

		// Solo Co-op: a coop map in a splitscreen game of its own, out of any session first. the Full game screen's Solo
		// Co-op, and the Practice screen's coop maps without a partner.
		bool start_solo_coop( const char* map, bool challenge = false );

		// the coop partner is in the session, ready for a map.
		bool partner_ready( ) const;

	private:
		void on_map_loaded( const map_loaded_event_t& event );
		void on_level_start( const level_start_event_t& event );
		void on_frame( const frame_event_t& event );

		// out of what runs now, into the map that this console line loads.
		bool leave_for( const std::string& load );

		bool start_chamber( const char* map, const char* );
		void forget_start_map( );

		char      m_map[ max_store_map ]{ };  // the one on its way, until another loads; "" for none
		bool      m_challenge{ };             // and whether it is in challenge mode
		MenuStart m_after_online;             // the line that loads it, while an online level is left for it
	};
}

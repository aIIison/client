#pragma once

#include "events.h"
#include "feature.h"
#include "server/entity_list.h"
#include "server/global_vars.h"

#include <cstdint>

namespace p2sr {

	// whether fix_viewmodel looks at the player when a level starts: in single player, where the server has
	// one slot and always runs in this process, and not in a demo. the game state can't say yet that the
	// server runs, as its first frame comes after level_start.
	bool restores_view_model( bool enabled, std::int32_t max_clients, bool demo_playback ) noexcept;

	// fix_viewmodel: a single player level can start without the player's view model, and then the portal gun is
	// missing for good. at each start the server's own CreateViewModel runs, which makes one only when there is none;
	// the held weapon's SetViewModel then gives it a model, as the game crashes without. game thread only.
	class ViewmodelRestore : public Feature< ViewmodelRestore > {
	public:
		ViewmodelRestore( );
		~ViewmodelRestore( ) override;

		// finds CreateViewModel and the server's globals.
		void install( ) override;
		void remove( ) override;
		void report( Report& report ) const override;

		// makes the view model if the player has none.
		void on_level_start( const level_start_event_t& event );

	private:
		// report( ) says what it did at this level's start, off or on.
		bool hears( ) const noexcept override {
			return true;
		}

		const sdk::CBaseEntityList* const* m_entity_list{ };
		const sdk::CGlobalVars*            m_globals{ };

		// at the start of the level that is played: it looked for a missing view model, and made one.
		bool m_looked{ };
		bool m_made{ };
	};

}

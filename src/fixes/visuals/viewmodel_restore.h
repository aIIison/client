#pragma once

#include "abi.h"
#include "game_state.h"
#include "interfaces/server.h"
#include "portal2_context.h"

#include <atomic>
#include <cstddef>
#include <cstdint>

namespace p2sr {

	// whether fix_viewmodel looks at the player when a level starts: in single player, where the server has
	// one slot and always runs in this process, and not in a demo. the game state can't say yet that the
	// server runs, as its first frame comes after level_start.
	bool restores_view_model( bool enabled, std::int32_t max_clients, bool demo_playback ) noexcept;

	// fix_viewmodel: a single player level can start without the player's view model, often after a loaded
	// save, and then the portal gun is missing for good. at each start the server's own CreateViewModel
	// runs for it, which makes one only when there is none, as a spawn does. the new one has no model until
	// the held weapon's SetViewModel gives it the weapon's, and the game crashes on a held weapon without.
	// always on, as it only brings back the stock state. nothing runs per frame. game thread only.
	class ViewmodelRestore {
	public:
		ViewmodelRestore( ) = default;
		~ViewmodelRestore( );
		ViewmodelRestore( const ViewmodelRestore& )            = delete;
		ViewmodelRestore& operator=( const ViewmodelRestore& ) = delete;

		// finds CreateViewModel and the server's globals. false when a signature isn't on this OS or
		// doesn't match.
		bool install( const portal2_modules_t& modules );
		void remove( );

		void set_enabled( bool enabled ) noexcept {
			m_enabled.store( enabled, std::memory_order_relaxed );
		}

		bool installed( ) const noexcept {
			return m_create != nullptr;
		}

		// a level started: makes the view model if the player has none.
		void level_start( const game_state_t* state );

	private:
		using create_fn_t = void( P2SR_THISCALL* )( sdk::CBasePlayer* player, std::int32_t index );

		create_fn_t                        m_create{ };
		const sdk::CBaseEntityList* const* m_entity_list{ };
		const sdk::CGlobalVars*            m_globals{ };
		std::atomic_bool                   m_enabled{ };
	};

}

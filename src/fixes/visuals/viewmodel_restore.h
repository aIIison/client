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

	// fix_viewmodel: a single player level can start without the player's view model, and then the portal gun is
	// missing for good. at each start the server's own CreateViewModel runs, which makes one only when there is none;
	// the held weapon's SetViewModel then gives it a model, as the game crashes without. game thread only.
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

		// a level started: makes the view model if the player has none. false when the player's handles aren't
		// where CreateViewModel reads them; the fix is off from then on.
		bool level_start( const game_state_t* state );

	private:
		using create_fn_t = void( P2SR_THISCALL* )( sdk::CBasePlayer* player, std::int32_t index );

		create_fn_t                        m_create{ };
		const sdk::CBaseEntityList* const* m_entity_list{ };
		const sdk::CGlobalVars*            m_globals{ };
		std::int32_t                       m_handles{ };  // where CreateViewModel reads the player's handles
		std::atomic_bool                   m_enabled{ };
	};

}

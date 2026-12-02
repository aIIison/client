#pragma once

#include "abi.h"
#include "address.h"
#include "game_state.h"
#include "portal2_context.h"

#include <atomic>
#include <cstddef>
#include <cstdint>

namespace p2sr {

	// whether fix_viewmodel looks at the player when a level starts: the
	// server has one client slot (single player, whose server always runs in
	// this process) and no demo plays. The server's own frame hasn't run yet
	// when level_start comes, so the game state can't say it runs.
	bool restores_view_model( bool enabled, std::int32_t max_clients, bool demo_playback ) noexcept;

	// fix_viewmodel (#546): the portal gun can go missing in single player:
	// a level starts with the player's view model gone (often after a save
	// was loaded), and nothing in the game makes it again. Each time a single
	// player level starts, the server's own CreateViewModel runs for the
	// player's first view model; it makes one only when the player has none,
	// exactly as the player's spawn does. A new view model has no model: the
	// held weapon's own SetViewModel gives it the weapon's, as the weapon's
	// deploy would (the game crashes on a held weapon whose view model has
	// none). Always on: it only brings back the stock state. Nothing runs
	// per frame. Everything on the game thread.
	class ViewmodelRestore {
	public:
		ViewmodelRestore( ) = default;
		~ViewmodelRestore( );
		ViewmodelRestore( const ViewmodelRestore& )            = delete;
		ViewmodelRestore& operator=( const ViewmodelRestore& ) = delete;

		// finds CreateViewModel and the server's globals; false when a
		// signature isn't on this OS or doesn't match.
		bool install( const portal2_modules_t& modules );
		void remove( );

		void set_enabled( bool enabled ) noexcept {
			m_enabled.store( enabled, std::memory_order_relaxed );
		}

		bool installed( ) const noexcept {
			return m_create != nullptr;
		}

		// a level started: make the view model if the player has none.
		void level_start( const game_state_t* state );

	private:
		using create_fn_t = void( P2SR_THISCALL* )( void* player, std::int32_t index );

		create_fn_t m_create{ };
		// the server entity behind a handle; null for a stale or no handle.
		void* handle_entity( std::uint32_t handle ) const noexcept;

		std::ptrdiff_t               m_view_models{ };  // m_hViewModel's offset in the player
		std::ptrdiff_t               m_active_weapon{ };
		std::size_t                  m_set_view_model_slot{ };
		void* const*                 m_entity_list{ };  // the server's CBaseEntityList*
		std::size_t                  m_base_entity_slot{ };
		const sdk::server_globals_t* m_globals{ };
		std::atomic_bool             m_enabled{ };
	};

}

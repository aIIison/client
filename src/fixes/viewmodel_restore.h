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
	// server runs in this process with one client slot (single player), and
	// no demo plays.
	bool restores_view_model( bool enabled, bool server_visible, std::int32_t max_clients, bool demo_playback ) noexcept;

	// fix_viewmodel (#546): the portal gun can go missing in single player:
	// a level starts with the player's view model gone (often after a save
	// was loaded), and nothing in the game makes it again. Each time a single
	// player level starts, the server's own CreateViewModel runs for the
	// player's first view model; it makes one only when the player has none,
	// exactly as the player's spawn does. Always on: it only brings back the
	// stock state. Nothing runs per frame. Everything on the game thread.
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

		// view models made since the client started, for p2sr_feature.
		std::uint32_t restored( ) const noexcept {
			return m_restored;
		}

	private:
		using create_fn_t = void( P2SR_THISCALL* )( void* player, std::int32_t index );

		create_fn_t                  m_create{ };
		std::ptrdiff_t               m_view_models{ };  // m_hViewModel's offset in the player
		std::size_t                  m_base_entity_slot{ };
		const sdk::server_globals_t* m_globals{ };
		std::atomic_bool             m_enabled{ };
		std::uint32_t                m_restored{ };
	};

}

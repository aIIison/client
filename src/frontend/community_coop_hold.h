#pragma once

#include "client/community_coop.h"
#include "typed_hook.h"

#include <atomic>

namespace p2sr {

	// the coop lobby takes a partner through a coop workshop map itself, so the game's own way there stands still: it
	// would download the map without a press, or wait for ever while ugc_download_guard holds its downloads. what the
	// host of a stock game waits for is still sent. off, the game runs as it does. game thread only.
	class CommunityCoopHold {
	public:
		// the game would send the maps this player played now, which its host waits for before it names the map.
		using history_fn_t = void ( * )( void* context );

		CommunityCoopHold( ) = default;
		~CommunityCoopHold( );
		CommunityCoopHold( const CommunityCoopHold& )            = delete;
		CommunityCoopHold& operator=( const CommunityCoopHold& ) = delete;

		// false, changing nothing, when the game's function wasn't found.
		bool install( history_fn_t history, void* context );
		void remove( );

		void set_enabled( bool enabled ) noexcept {
			m_enabled.store( enabled, std::memory_order_relaxed );
		}

		// whether the client takes a partner through such a map now.
		bool holding( ) const noexcept {
			return m_Update.installed( ) && m_enabled.load( std::memory_order_relaxed );
		}

		// back to idle. true when the player's history was due.
		static bool stop( sdk::C_CommunityCoopManager& manager ) noexcept;

	private:
		static void Update( sdk::C_CommunityCoopManager* manager, float frame_time );

		static CommunityCoopHold* m_instance;

		static inline Hook< void( sdk::C_CommunityCoopManager*, float ) > m_Update;

		std::atomic_bool m_enabled{ };
		history_fn_t     m_history{ };
		void*            m_context{ };
	};

}

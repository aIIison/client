#pragma once

#include "client/community_coop.h"
#include "component.h"
#include "typed_hook.h"

namespace p2sr {
	// the coop lobby takes a partner through a coop workshop map itself, so the game's own way there stands still: it
	// would download the map without a press, or wait for ever while ugc_download_guard holds its downloads. what the
	// host of a stock game waits for is still sent. with the lobby off, the game runs as it does. game thread only.
	class CommunityCoopHold : public SelfAdding< CommunityCoopHold, Component > {
	public:
		CommunityCoopHold( );
		~CommunityCoopHold( ) override;

		void install( ) override;
		void remove( ) override;

		void report( Report& report ) const override;

		// whether the client takes a partner through such a map now.
		bool holding( ) const;

		// back to idle. true when the player's history was due.
		static bool stop( sdk::C_CommunityCoopManager& manager ) noexcept;

	private:
		static void Update( sdk::C_CommunityCoopManager* manager, float frame_time );

		static CommunityCoopHold* m_instance;

		static inline Hook< void( sdk::C_CommunityCoopManager*, float ) > m_Update;
	};
}

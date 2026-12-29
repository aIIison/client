#pragma once

#include "client/hud.h"
#include "feature.h"
#include "typed_hook.h"

#include <atomic>

namespace p2sr {

	// hide_coop_score: the game's coop score panel (CHudMultiplayerBasicInfo, the portal and step counts in
	// coop and its demos) never draws while the row is on, as its draw test says no. off, the game's own
	// test decides again from the next frame. only this client's HUD changes. game thread only.
	class HideCoopScore : public Feature< HideCoopScore > {
	public:
		HideCoopScore( );
		~HideCoopScore( ) override;

		// replaces the panel's ShouldDraw slot.
		void install( ) override;
		void remove( ) override;

	private:
		static bool ShouldDraw( sdk::CHudMultiplayerBasicInfo* panel );

		static HideCoopScore* m_instance;

		static inline Hook< bool( sdk::CHudMultiplayerBasicInfo* ) > m_ShouldDraw;

		std::atomic_bool m_reported{ };  // the first hidden draw was logged
	};

}

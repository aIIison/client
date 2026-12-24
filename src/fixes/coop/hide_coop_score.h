#pragma once

#include "client/hud.h"
#include "portal2_context.h"
#include "typed_hook.h"

#include <atomic>

namespace p2sr {

	// hide_coop_score: the game's coop score panel (CHudMultiplayerBasicInfo, the portal and step counts in
	// coop and its demos) never draws while the row is on, as its draw test says no. off, the game's own
	// test decides again from the next frame. only this client's HUD changes. game thread only.
	class HideCoopScore {
	public:
		HideCoopScore( ) = default;
		~HideCoopScore( );
		HideCoopScore( const HideCoopScore& )            = delete;
		HideCoopScore& operator=( const HideCoopScore& ) = delete;

		// replaces the panel's ShouldDraw slot. false, changing nothing, when the signature isn't on this
		// OS or doesn't match.
		bool install( const portal2_modules_t& modules );
		void remove( );

		void set_enabled( bool enabled ) noexcept {
			m_enabled.store( enabled, std::memory_order_relaxed );
		}

		bool installed( ) const noexcept {
			return m_ShouldDraw.installed( );
		}

	private:
		static bool ShouldDraw( sdk::CHudMultiplayerBasicInfo* panel );

		static HideCoopScore* m_instance;

		static inline Hook< bool( sdk::CHudMultiplayerBasicInfo* ) > m_ShouldDraw;

		std::atomic_bool m_enabled{ };
		std::atomic_bool m_reported{ };  // the first hidden draw was logged
	};

}

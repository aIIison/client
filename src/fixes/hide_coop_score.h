#pragma once

#include "abi.h"
#include "hook.h"
#include "portal2_context.h"

#include <atomic>

namespace p2sr {

	// hide_coop_score (#335): the game's coop score panel
	// (CHudMultiplayerBasicInfo, the portal and step counts in coop and in
	// coop demos) never draws. Its draw test is answered with no while the
	// row is on; off, the game's own test runs again from the next frame.
	// Only this client's HUD changes. Everything on the game thread.
	class HideCoopScore {
	public:
		HideCoopScore( ) = default;
		~HideCoopScore( );
		HideCoopScore( const HideCoopScore& )            = delete;
		HideCoopScore& operator=( const HideCoopScore& ) = delete;

		// replaces the panel's ShouldDraw slot; false, changing nothing, when
		// the signature isn't on this OS or doesn't match.
		bool install( const portal2_modules_t& modules );
		void remove( );

		void set_enabled( bool enabled ) noexcept {
			m_enabled.store( enabled, std::memory_order_relaxed );
		}

		bool installed( ) const noexcept {
			return m_should_draw.installed( );
		}

	private:
		using should_draw_fn_t = bool( P2SR_THISCALL* )( void* );

		static bool P2SR_THISCALL_HOOK ShouldDraw( void* self P2SR_EDX );

		static HideCoopScore* m_instance;

		VmtHook          m_should_draw;
		std::atomic_bool m_enabled{ };
		std::atomic_bool m_reported{ };  // the first hidden draw was logged
	};

}

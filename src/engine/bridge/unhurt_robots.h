#pragma once

#include "typed_hook.h"

#include <array>
#include <cstdint>

namespace p2sr {

	namespace sdk {
		class CBasePlayer;
	}

	// the robots that the client made unhurtable. in co-op the game plays a robot's death at every hit that would kill
	// it, before it asks whether it can be hurt (docs/re/coop.md, "The death of a robot that lives on"). so no hit
	// reaches these. game thread only.
	class UnhurtRobots {
	public:
		// false, changing nothing, when the players' method can't be hooked.
		static bool install( const Module& server );
		static void remove( );

		// a player (0 blue, 1 orange) is one of them from now on; null for none.
		static void set( std::int32_t player, const sdk::CBasePlayer* robot ) noexcept;

		// a hit on it does nothing. a spawn ends that: it makes a robot hurtable again.
		static bool has( sdk::CBasePlayer* robot ) noexcept;

	private:
		static int OnTakeDamage( sdk::CBasePlayer* robot, const void* damage );

		static inline Hook< int( sdk::CBasePlayer*, const void* damage ) > m_OnTakeDamage;

		static inline std::array< const sdk::CBasePlayer*, 2 > m_robots{ };
	};

}

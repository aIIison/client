#pragma once

#include "typed_hook.h"

#include <array>
#include <cstdint>

namespace p2sr {

	namespace sdk {
		class CBasePlayer;
		struct CTakeDamageInfo;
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

		// a hit is kept from one of them.
		static void keep_off( const sdk::CBasePlayer* robot, const sdk::CTakeDamageInfo& damage ) noexcept;

		// how many of those would have killed a player (0 blue, 1 orange), for the game tests.
		static std::uint32_t deadly_hits( std::int32_t player ) noexcept;

	private:
		static int OnTakeDamage( sdk::CBasePlayer* robot, const sdk::CTakeDamageInfo* damage );

		static inline Hook< int( sdk::CBasePlayer*, const sdk::CTakeDamageInfo* damage ) > m_OnTakeDamage;

		static inline std::array< const sdk::CBasePlayer*, 2 > m_robots{ };
		static inline std::array< std::uint32_t, 2 >           m_deadly_hits{ };
	};

}

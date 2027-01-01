#pragma once

#include "game_modules.h"
#include "game_state.h"
#include "interface.h"
#include "class_vmt.h"
#include "virtual.h"

#include <cstddef>
#include <cstdint>

namespace p2sr::sdk {

	struct CUserCmd;

	// m_nPlayerCond bits: the player's taunt plays, or it points at the place of a ping. the names are ours
	// (docs/re/demo_playback.md).
	inline constexpr std::int64_t condition_taunting{ 1 };
	inline constexpr std::int64_t condition_pointing{ 2 };

	// m_InAirState of a player who jumped; 0 on the ground, 3 off it without a jump. the name is ours
	// (docs/re/demo_playback.md).
	inline constexpr std::int32_t air_jumped{ 1 };

	// the engine's paint powers: which gel is on a surface, and no_gel for none. the names are ours
	// (docs/re/engine_events.md).
	inline constexpr std::int32_t bounce_gel{ 0 };
	inline constexpr std::int32_t speed_gel{ 2 };
	inline constexpr std::int32_t no_gel{ 4 };

	// a hit, up to how hard it is (docs/re/coop.md, "The death of a robot that lives on").
	struct CTakeDamageInfo {
		vector_t      m_vecDamageForce;
		vector_t      m_vecDamagePosition;
		vector_t      m_vecReportedPosition;
		std::uint32_t m_hInflictor;
		std::uint32_t m_hAttacker;
		std::uint32_t m_hWeapon;
		float         m_flDamage;
	};
	static_assert( offsetof( CTakeDamageInfo, m_flDamage ) == 0x30, "Portal 2 CTakeDamageInfo ABI changed" );

	// the class of Portal 2's players (docs/re/coop_spawn.md). what is in one is CBasePlayer's (server/entities.h).
	class CPortal_Player : public Interface {
	public:
		using VirtualDtor::Virtual;

		union {
			// every hit on the player; in co-op one that would kill plays the robot's death first (docs/re/coop.md, "The
			// death of a robot that lives on").
			Virtual< int( const CTakeDamageInfo* damage ), 67, windows_only > OnTakeDamage;

			// once a server tick, runs the commands that came in for the player.
			Virtual< void( ), 108 > PhysicsSimulate;

			// runs one of them.
			Virtual< void( CUserCmd* command, void* move_helper ), 453 > PlayerRunCommand;
		};

		// its constructor stores it. GCC has the constructors of its bases in there too.
		static inline VMT< CPortal_Player > vmt{
		    server,
		    "EC 51 53 56 57 8B F1 E8 ? ? ? ? C7 86 ? ? ? ? ? ? ? ? C7 06 [? ? ? ?]",
		    "45 08 83 EC 0C C7 00 [? ? ? ?] 05",
		};
	};
	static_assert( sizeof( CPortal_Player ) == 1, "nothing may stand before a Virtual" );

}

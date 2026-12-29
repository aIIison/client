#pragma once

#include "math_types.h"
#include "tier1/utl_containers.h"

#include <cstddef>
#include <cstdint>

namespace p2sr::sdk {

	// the bits of weaponsubtype in a command that is sent (usercmd.cpp).
	inline constexpr std::size_t WEAPON_SUBTYPE_BITS{ 6 };

	// CUserCmd, the public SDK's layout (usercmd.h) with Portal 2's own fields after it. how the game's code shows the
	// offsets: docs/re/engine_events.md for the first fields, docs/re/input_hud.md, "Supplying a player's commands",
	// for the rest.
	struct CUserCmd {
		void*         m_vmt;
		std::int32_t  command_number;
		std::int32_t  tick_count;
		vec3_t        viewangles;
		float         forwardmove;
		float         sidemove;
		float         upmove;
		std::uint32_t buttons;
		std::uint8_t  impulse;
		std::int32_t  weaponselect;
		std::int32_t  weaponsubtype;
		std::int32_t  random_seed;
		std::int16_t  mousedx;
		std::int16_t  mousedy;
		bool          hasbeenpredicted;
		std::int16_t  m_used;                       // the entity this command uses, as its client found it; 0 for none
		std::int16_t  m_used_through;               // the prop_portal it is used through; 0 for none
		std::uint8_t  m_unknown_42[ 0x60 - 0x42 ];  // Portal 2's other fields (+0x42 and +0x44), then head tracking
	};

	static_assert( offsetof( CUserCmd, command_number ) == 0x04, "CUserCmd ABI changed" );
	static_assert( offsetof( CUserCmd, viewangles ) == 0x0c, "CUserCmd ABI changed" );
	static_assert( offsetof( CUserCmd, forwardmove ) == 0x18, "CUserCmd ABI changed" );
	static_assert( offsetof( CUserCmd, buttons ) == 0x24, "CUserCmd ABI changed" );
	static_assert( offsetof( CUserCmd, impulse ) == 0x28, "CUserCmd ABI changed" );
	static_assert( offsetof( CUserCmd, weaponselect ) == 0x2c, "CUserCmd ABI changed" );
	static_assert( offsetof( CUserCmd, random_seed ) == 0x34, "CUserCmd ABI changed" );
	static_assert( offsetof( CUserCmd, mousedx ) == 0x38, "CUserCmd ABI changed" );
	static_assert( offsetof( CUserCmd, hasbeenpredicted ) == 0x3c, "CUserCmd ABI changed" );
	static_assert( offsetof( CUserCmd, m_used ) == 0x3e, "CUserCmd ABI changed" );
	static_assert( sizeof( CUserCmd ) == 0x60, "CUserCmd ABI changed" );

	// one packet of commands waiting for the player's PhysicsSimulate (the public SDK's player.h;
	// docs/re/coop_spawn.md).
	struct CCommandContext {
		CUtlVector< CUserCmd > cmds;
		std::int32_t           numcmds;
		std::int32_t           totalcmds;
		std::int32_t           dropped_packets;
		bool                   paused;
	};

	static_assert( offsetof( CCommandContext, numcmds ) == 0x14, "CCommandContext ABI changed" );
	static_assert( offsetof( CCommandContext, dropped_packets ) == 0x1c, "CCommandContext ABI changed" );
	static_assert( sizeof( CCommandContext ) == 0x24, "CCommandContext ABI changed" );

}

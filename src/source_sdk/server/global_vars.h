#pragma once

#include <cstddef>
#include <cstdint>

namespace p2sr::sdk {

	struct edict_t;

	// how the level that runs began: eLoadType below (edict.h).
	enum MapLoadType_t : std::int32_t {
		MapLoad_NewGame    = 0,  // map, restart_level, and a changelevel without a landmark
		MapLoad_LoadGame   = 1,  // a save, also the one that a death loads
		MapLoad_Transition = 2,  // from the level before it
		MapLoad_Background = 3,
	};

	// the server's CGlobalVars, as the public Alien Swarm SDK lays it out (globalvars_base.h, edict.h). Portal
	// 2 itself reads tickcount at 0x18 and pEdicts at 0x58, which pins the layout (docs/re/engine_events.md).
	struct CGlobalVars {
		float        realtime;
		std::int32_t framecount;
		float        absoluteframetime;
		float        curtime;
		float        frametime;
		std::int32_t maxClients;
		std::int32_t tickcount;
		float        interval_per_tick;
		float        interpolation_amount;
		std::int32_t simTicksThisFrame;
		std::int32_t network_protocol;
		void*        pSaveData;
		bool         m_bClient;
		std::int32_t nTimestampNetworkingBase;
		std::int32_t nTimestampRandomizeWindow;
		const char*  mapname;
		std::int32_t mapversion;
		const char*  startspot;
		std::int32_t eLoadType;
		bool         bMapLoadFailed;
		bool         deathmatch;
		bool         coop;
		bool         teamplay;
		std::int32_t maxEntities;
		std::int32_t serverCount;
		edict_t*     pEdicts;
	};

	// the client's CGlobalVarsBase is the first part of the same layout.
	using CGlobalVarsBase = CGlobalVars;

	static_assert( offsetof( CGlobalVars, tickcount ) == 0x18, "CGlobalVarsBase ABI changed" );
	static_assert( offsetof( CGlobalVars, mapname ) == 0x3c, "CGlobalVars ABI changed" );
	static_assert( offsetof( CGlobalVars, eLoadType ) == 0x48, "CGlobalVars ABI changed" );
	static_assert( offsetof( CGlobalVars, pEdicts ) == 0x58, "CGlobalVars ABI changed" );

}

#pragma once

#include "game_state.h"

#include <cstddef>
#include <cstdint>

// what a demo file is made of (the public SDK's demoformat.h; docs/re/engine_events.md).
namespace p2sr::sdk {

	inline constexpr char DEMO_HEADER_ID[]{ "HL2DEMO" };
	inline constexpr int  DEMO_PROTOCOL{ 4 };

	inline constexpr std::size_t MAX_OSPATH{ 260 };

	// a demo's first bytes.
	struct demoheader_t {
		char         demofilestamp[ sizeof( DEMO_HEADER_ID ) ];
		std::int32_t demoprotocol;
		std::int32_t networkprotocol;
		char         servername[ MAX_OSPATH ];
		char         clientname[ MAX_OSPATH ];
		char         mapname[ MAX_OSPATH ];
		char         gamedirectory[ MAX_OSPATH ];
		float        playback_time;  // seconds
		std::int32_t playback_ticks;
		std::int32_t playback_frames;
		std::int32_t signonlength;  // bytes, right after the header
	};

	static_assert( offsetof( demoheader_t, mapname ) == 536, "demoheader_t ABI changed" );
	static_assert( sizeof( demoheader_t ) == 1072, "demoheader_t ABI changed" );

	// what a frame after the header holds.
	enum : std::uint8_t {
		dem_signon       = 1,
		dem_packet       = 2,
		dem_synctick     = 3,
		dem_consolecmd   = 4,
		dem_usercmd      = 5,
		dem_datatables   = 6,
		dem_stop         = 7,
		dem_customdata   = 8,
		dem_stringtables = 9,
	};

	// const.h's.
	inline constexpr std::size_t MAX_SPLITSCREEN_CLIENTS{ 2 };

	// the view of each split-screen slot, at the start of a packet or a sign-on.
	struct democmdinfo_t {
		struct Split_t {
			std::int32_t flags;
			vector_t     viewOrigin;
			vector_t     viewAngles;
			vector_t     localViewAngles;

			// the same, resampled.
			vector_t viewOrigin2;
			vector_t viewAngles2;
			vector_t localViewAngles2;
		};

		Split_t u[ MAX_SPLITSCREEN_CLIENTS ];
	};

	static_assert( offsetof( democmdinfo_t::Split_t, viewOrigin ) == 4, "democmdinfo_t ABI changed" );
	static_assert( offsetof( democmdinfo_t::Split_t, viewAngles ) == 16, "democmdinfo_t ABI changed" );
	static_assert( sizeof( democmdinfo_t::Split_t ) == 76, "democmdinfo_t ABI changed" );
	static_assert( sizeof( democmdinfo_t ) == 152, "democmdinfo_t ABI changed" );

}

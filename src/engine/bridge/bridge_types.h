#pragma once

#include "bridge_logic.h"
#include "callback.h"
#include "coop_logic.h"
#include "demo_recorder_data.h"
#include "entity_field.h"
#include "game_state.h"
#include "server/user_command.h"
#include "server/variant.h"

#include <array>
#include <cstdint>

namespace p2sr {

	// where the engine bridge is; p2sr_status prints it.
	enum class bridge_state_t : std::uint8_t {
		off,      // not installed
		waiting,  // the core loaded first; waiting for the client module
		hooked,   // the frame hook is in; the rest installs on the game thread
		running,  // installed; the parts that failed are listed
		failed,   // the client module never came, or its frame hook failed
	};

	const char* bridge_state_text( bridge_state_t state ) noexcept;

	// the client's own p2sr_status lines, a line of the host's coop sync, and p2sr_trace turned on or off.
	using status_fn_t    = void ( * )( void* context, print_fn_t print, void* print_context );
	using coop_sync_fn_t = void ( * )( void* context, std::int32_t count, const char* const* arguments );
	using trace_fn_t     = void ( * )( void* context, bool enabled );

	// split screen: a slot's view centre from the screen's, and the frame it was last on the screen in.
	struct view_centre_t {
		std::int32_t  m_x;
		std::int32_t  m_y;
		std::uint64_t m_frame;
	};

	// where a player's inputs come from in place of its client's (set_command_source).
	struct command_source_t {
		command_source_fn_t m_source;
		void*               m_context;
	};

	// who touched the end flags in this attempt, the local player first.
	using player_flags_t = std::array< bool, 2 >;

	// the demo that records, whether its first tick is still to come, and the folder the game may write demos to.
	struct demo_recording_t {
		DemoRecorderData::recording_t m_recording;
		bool                          m_waiting;
		char                          m_folder[ 260 ];
	};

	// the level's, the timer's and the demo's trackers as a savestate saw them.
	struct savestate_trackers_t {
		LevelTracker     m_level;
		CoopLevelTracker m_coop_level;
		CmTimerTracker   m_cm_timer;
		RunStartHold     m_run_start;
		player_flags_t   m_flags_touched;
		demo_recording_t m_demo;
	};

}

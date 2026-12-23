#pragma once

#include "abi.h"
#include "bridge_logic.h"
#include "coop_logic.h"
#include "demo_recorder_data.h"
#include "game_state.h"
#include "interfaces/entity_field.h"

#include <array>
#include <cstdint>

namespace p2sr {

	namespace sdk {
		struct CUserCmd;
		struct variant_t;
	}

	// where the engine bridge is; p2sr_status prints it.
	enum class bridge_state_t : std::uint8_t {
		off,          // not installed
		waiting,      // the core loaded first; waiting for the client module
		hooked,       // the frame hook is in; the rest installs on the game thread
		running,      // installed; the parts that failed are listed
		unsupported,  // no module names for this OS
		failed,       // the client module never came, or its frame hook failed
	};

	const char* bridge_state_text( bridge_state_t state ) noexcept;

	// the game's functions the bridge hooks (docs/re/engine_events.md).
	using frame_stage_notify_fn_t = void( P2SR_THISCALL* )( void* self, int stage );
	using client_void_fn_t        = void( P2SR_THISCALL* )( void* self );
	using game_frame_fn_t         = void( P2SR_THISCALL* )( void* self, bool simulating );
	using level_init_fn_t         = bool( P2SR_THISCALL* )( void* self, const char* map, const char* entities,
                                                    const char* old_level, const char* landmark, bool load_game,
                                                    bool background );
	using start_recording_fn_t    = int( P2SR_THISCALL* )( void* self, const char* name, bool continuously );
	using stop_recording_fn_t     = void( P2SR_THISCALL* )( void* self );
	using set_signon_state_fn_t   = void( P2SR_THISCALL* )( void* self, int state );
	using accept_input_fn_t = bool( P2SR_THISCALL* )( void* self, const char* input, void* activator, void* caller,
	                                                  sdk::variant_t value, int output );
	using accept_input_pointer_fn_t = bool( P2SR_THISCALL* )( void* self, const char* input, void* activator,
	                                                          void* caller, const sdk::variant_t* value, int output );
	using coop_start_fn_t           = void( P2SR_THISCALL* )( void* self );
	using portal_placement_fn_t     = void( P2SR_THISCALL* )( void* self );
	using end_touch_fn_t            = void( P2SR_THISCALL* )( void* self, void* other );
	using process_usercmds_fn_t     = void( P2SR_THISCALL* )( void* self, sdk::CUserCmd* commands, int count, int total,
                                                          int dropped, bool paused );
	using dispatch_user_message_fn_t = bool( P2SR_THISCALL* )( void* self, int type, void* data );
	using should_draw_fn_t           = bool( P2SR_THISCALL* )( void* self );

	// and the ones it calls.
	using ui_game_data_fn_t        = void*(P2SR_CDECL*)( );
	using find_sound_fn_t          = void*(P2SR_CDECL*)( const char* sample );
	using start_single_player_fn_t = void( P2SR_THISCALL* )( void* self, const char* map, const char* save,
	                                                         const char* play );
	using set_vector_fn_t          = void( P2SR_THISCALL* )( void* self, const vector_t& value );
	using global_index_fn_t        = std::int32_t( P2SR_CDECL* )( const char* name );
	using global_counter_fn_t      = void( P2SR_CDECL* )( std::int32_t index, std::int32_t counter );

	// the count of the player's beams follows the handle of its own (docs/re/map_triggers.md).
	struct tractor_beam_t {
		std::uint32_t m_handle;
		std::int32_t  m_count;
	};

	// split screen: a slot's view centre from the screen's, and the frame it was last on the screen in.
	struct view_centre_t {
		std::int32_t  m_x;
		std::int32_t  m_y;
		std::uint64_t m_frame;
	};

	// server_entity's portal and portal gun fields, looked for in the first one's data map.
	struct portal_fields_t {
		bool                                m_looked{ };
		sdk::entity_field_t< std::uint8_t > m_linkage;  // CProp_Portal m_iLinkageGroupID
		sdk::entity_field_t< std::uint8_t > m_second;   // CProp_Portal m_bIsPortal2
		sdk::entity_field_t< std::uint8_t > m_placed;   // CProp_Portal m_bActivated
	};

	struct gun_fields_t {
		bool                                m_looked{ };
		sdk::entity_field_t< std::uint8_t > m_linkage;  // CWeaponPortalgun m_iPortalLinkageGroupID
	};

	// where a player's inputs come from in place of its client's (set_command_source).
	struct command_source_t {
		command_source_fn_t m_source;
		void*               m_context;
	};

	// who touched the end flags in this attempt, the local player first.
	using player_flags_t = std::array< bool, 2 >;

	// the demo that records, and whether its first tick is still to come.
	struct demo_recording_t {
		DemoRecorderData::recording_t m_recording;
		bool                          m_waiting;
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

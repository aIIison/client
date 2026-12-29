#pragma once

// P2SR Client mod API, version 1.2.
//
// This is the whole contract between the client and a native mod: a mod is
// a .dll (Windows) or .so (Linux) that exports p2sr_mod_init and talks to
// the client only through the function table it receives there. Content
// mods (documents, stylesheets, fonts and images, no code) don't use this
// header; see docs/modding.md.
//
// The header is plain C (C99 and later) and also compiles as C++, so a mod
// can be built with any compiler that targets the game's platform: MSVC,
// Clang or MinGW on Windows, GCC or Clang on Linux, always 32-bit x86.
//
// Rules that hold for every function and struct below:
// - Game thread. The client calls the mod only on the game's main thread,
//   and the mod calls the table only from that thread, unless a comment says
//   otherwise. A mod that runs its own threads hands results back itself.
// - No allocation across the boundary. Strings and structs the mod passes in
//   are copied before the call returns, unless a comment says they are
//   borrowed. Strings the client hands out are borrowed: valid for as long
//   as the comment says and never freed by the mod.
// - Text is UTF-8. Paths use '/' on both OSes.
// - Fail closed. A call that can't do what was asked returns P2SR_FALSE, 0 or
//   an invalid handle and logs why; it never crashes the game.
// - Append-only. Within a major version, nothing in this header is removed,
//   reordered or changed; new functions go at the end of p2sr_api_t and new
//   fields at the end of their struct. Every growable struct starts with
//   uint32_t m_size, its size in bytes as the side that filled it knew it;
//   P2SR_HAS_FIELD tells whether a field is present. The small value types
//   p2sr_vector_t and p2sr_player_state_t never change and have no m_size.
//
// Licensing: this header is MIT-licensed (sdk/LICENSE). Mods may use any
// license; see the additional permission in LICENSE and docs/licensing-mods.md.

#include <stddef.h>
#include <stdint.h>

// the version this header describes. A mod built against major.minor loads
// on any client with the same major and an equal or newer minor.
#define P2SR_API_VERSION_MAJOR 1
#define P2SR_API_VERSION_MINOR 2
#define P2SR_API_VERSION       ( ( (uint32_t)P2SR_API_VERSION_MAJOR << 16 ) | (uint32_t)P2SR_API_VERSION_MINOR )

#define P2SR_API_MAJOR( version ) ( (uint32_t)( version ) >> 16 )
#define P2SR_API_MINOR( version ) ( (uint32_t)( version ) & 0xFFFFu )

// whether a client offering client_version can run a mod built for
// mod_version: same major, and the client's minor is at least the mod's.
#define P2SR_API_COMPATIBLE( client_version, mod_version ) \
	( P2SR_API_MAJOR( client_version ) == P2SR_API_MAJOR( mod_version ) && P2SR_API_MINOR( client_version ) >= P2SR_API_MINOR( mod_version ) )

// whether a struct filled by the other side is large enough to hold a field:
// P2SR_HAS_FIELD( p2sr_api_t, api, toast ). Use it for anything added after
// the minor version you build against.
#define P2SR_HAS_FIELD( type, pointer, field ) \
	( ( pointer )->m_size >= offsetof( type, field ) + sizeof( ( (type*)0 )->field ) )

// every call across the boundary uses the C calling convention, written out
// so a compiler whose default differs still agrees with the client.
#if defined( _MSC_VER )
#define P2SR_CALL __cdecl
#elif defined( __i386__ )
#define P2SR_CALL __attribute__( ( cdecl ) )
#else
#define P2SR_CALL
#endif

// put P2SR_MOD_EXPORT on p2sr_mod_init so the client can find it.
#if defined( _WIN32 )
#define P2SR_MOD_EXPORT __declspec( dllexport )
#else
#define P2SR_MOD_EXPORT __attribute__( ( visibility( "default" ) ) )
#endif

#ifdef __cplusplus
extern "C" {
#endif

// a C-compatible boolean: 0 is false, anything else true. A fixed 32-bit int,
// because bool's size isn't part of the C ABI every compiler shares.
typedef int32_t p2sr_bool_t;
#define P2SR_FALSE 0
#define P2SR_TRUE  1

// ---------------------------------------------------------------------------
// Enumerations. Each is a fixed-size integer with named constants, so its size
// never depends on the compiler. Values are never renumbered; new ones are
// added at the end.
// ---------------------------------------------------------------------------

// the player's mode. Run mode is for runs that count: practice_only mods are
// disabled in it (docs/modding.md, "Run legality").
typedef int32_t p2sr_run_mode_t;
#define P2SR_RUN_MODE_RUN      0
#define P2SR_RUN_MODE_PRACTICE 1

// our side of a coop session.
typedef int32_t p2sr_coop_role_t;
#define P2SR_COOP_NONE  0  // single player
#define P2SR_COOP_HOST  1  // this game runs the server and sees everything
#define P2SR_COOP_GUEST 2  // a partner hosts; server-only events may be unavailable

// message levels for log.
typedef int32_t p2sr_log_level_t;
#define P2SR_LOG_INFO    0
#define P2SR_LOG_WARNING 1
#define P2SR_LOG_ERROR   2

// the look of a toast.
typedef int32_t p2sr_toast_t;
#define P2SR_TOAST_INFO    0
#define P2SR_TOAST_SUCCESS 1
#define P2SR_TOAST_WARNING 2
#define P2SR_TOAST_ERROR   3

// the kind of value a setting holds.
typedef int32_t p2sr_setting_type_t;
#define P2SR_SETTING_TOGGLE  0  // on or off
#define P2SR_SETTING_INTEGER 1  // whole number in [minimum, maximum]
#define P2SR_SETTING_DECIMAL 2  // number in [minimum, maximum]
#define P2SR_SETTING_TEXT    3  // UTF-8 text
#define P2SR_SETTING_KEY     4  // a key binding, as the engine's key code

// the kind of value a published UI value holds.
typedef int32_t p2sr_value_type_t;
#define P2SR_VALUE_TOGGLE  0
#define P2SR_VALUE_INTEGER 1
#define P2SR_VALUE_DECIMAL 2
#define P2SR_VALUE_TEXT    3

// which of the client's timers a timer event or timer_ticks is about (1.1).
typedef int32_t p2sr_timer_t;
#define P2SR_TIMER_CHALLENGE_MODE 0  // the challenge mode timer
#define P2SR_TIMER_FULLGAME       1  // the fullgame timer (the autosplitter)

// held buttons in p2sr_player_state_t::m_buttons, the public Source SDK's
// IN_* bit values.
#define P2SR_BUTTON_ATTACK     ( 1u << 0 )
#define P2SR_BUTTON_JUMP       ( 1u << 1 )
#define P2SR_BUTTON_DUCK       ( 1u << 2 )
#define P2SR_BUTTON_FORWARD    ( 1u << 3 )
#define P2SR_BUTTON_BACK       ( 1u << 4 )
#define P2SR_BUTTON_USE        ( 1u << 5 )
#define P2SR_BUTTON_MOVE_LEFT  ( 1u << 9 )
#define P2SR_BUTTON_MOVE_RIGHT ( 1u << 10 )
#define P2SR_BUTTON_ATTACK2    ( 1u << 11 )

// ---------------------------------------------------------------------------
// Game state: the snapshot the client refreshes once per tick.
// ---------------------------------------------------------------------------

// a position, velocity or angle triple in Source units (angles in degrees).
typedef struct p2sr_vector_t {
	float m_x;
	float m_y;
	float m_z;
} p2sr_vector_t;

// one player as seen this tick.
typedef struct p2sr_player_state_t {
	p2sr_vector_t m_position;
	p2sr_vector_t m_velocity;
	p2sr_vector_t m_angles;
	uint32_t      m_buttons;       // P2SR_BUTTON_* bits held this tick
	float         m_forward_move;  // analog movement, -1 to 1
	float         m_side_move;     // analog movement, -1 to 1
	uint8_t       m_grounded;      // 1 when standing on the ground
	uint8_t       m_ducked;        // 1 when fully ducked
	uint8_t       m_known;         // 0 when the client can't see this player (e.g. a stock host never sends the partner)
	uint8_t       m_reserved;      // always 0
} p2sr_player_state_t;

// the longest map name, including the terminating zero.
#define P2SR_MAX_MAP_NAME 128

// the read-only game state. Owned by the client; see game_state for how long
// a pointer to it stays valid.
typedef struct p2sr_game_state_t {
	uint32_t            m_size;
	char                m_map[ P2SR_MAX_MAP_NAME ];  // map file name without extension; empty in the menu
	int32_t             m_tick;                      // server tick, or the client's tick on a coop guest
	float               m_interval_per_tick;         // seconds per tick, 1/60 in Portal 2
	uint8_t             m_loading;                   // 1 while a map loads
	uint8_t             m_paused;                    // 1 while paused (menu, console, pause command)
	uint8_t             m_challenge_mode;            // 1 when the map is played in challenge mode
	uint8_t             m_demo_recording;            // 1 while any demo records, the client's or another tool's
	uint8_t             m_demo_playback;             // 1 while a demo plays back
	uint8_t             m_server_visible;            // 1 when the server runs in this process (single player or coop host)
	uint8_t             m_coop_role;                 // a P2SR_COOP_* value
	uint8_t             m_splitscreen;               // 1 with two players on this machine
	p2sr_player_state_t m_player;                    // the local player (splitscreen: the one in control)
	p2sr_player_state_t m_partner;                   // the coop partner; m_known is 0 when not visible
} p2sr_game_state_t;

// ---------------------------------------------------------------------------
// Events. A listener gets the event id and a pointer to that event's payload
// struct below. The payload and every string and pointer in it are borrowed:
// valid only during the call, so copy what you keep. Players are 0 for the
// local player (or splitscreen slot 0) and 1 for the partner (or slot 1).
// ---------------------------------------------------------------------------

typedef int32_t p2sr_event_t;
#define P2SR_EVENT_MAP_LOADED     0   // p2sr_map_loaded_event_t
#define P2SR_EVENT_LEVEL_START    1   // p2sr_level_start_event_t
#define P2SR_EVENT_LEVEL_END      2   // p2sr_level_end_event_t
#define P2SR_EVENT_CM_TIMER_START 3   // p2sr_cm_timer_start_event_t
#define P2SR_EVENT_CM_TIMER_STOP  4   // p2sr_cm_timer_stop_event_t
#define P2SR_EVENT_PLAYER_SPAWN   5   // p2sr_player_spawn_event_t
#define P2SR_EVENT_RESTART        6   // p2sr_restart_event_t
#define P2SR_EVENT_DEMO_START     7   // p2sr_demo_start_event_t
#define P2SR_EVENT_DEMO_STOP      8   // p2sr_demo_stop_event_t
#define P2SR_EVENT_MODE_CHANGED   9   // p2sr_mode_changed_event_t
#define P2SR_EVENT_FRAME          10  // p2sr_frame_event_t
#define P2SR_EVENT_ENTITY_INPUT   11  // p2sr_entity_input_event_t
#define P2SR_EVENT_PORTAL_PLACED  12  // p2sr_portal_placed_event_t
#define P2SR_EVENT_CM_FLAGS       13  // p2sr_cm_flags_event_t
#define P2SR_EVENT_TIMER_START    14  // p2sr_timer_start_event_t (1.1)
#define P2SR_EVENT_TIMER_SPLIT    15  // p2sr_timer_split_event_t (1.1)
#define P2SR_EVENT_TIMER_RESET    16  // p2sr_timer_reset_event_t (1.1)
#define P2SR_EVENT_TIMER_FINISH   17  // p2sr_timer_finish_event_t (1.1)
#define P2SR_EVENT_COUNT          18  // the number of events in this version

// a map finished loading; comes before level_start.
typedef struct p2sr_map_loaded_event_t {
	uint32_t    m_size;
	const char* m_map;
} p2sr_map_loaded_event_t;

// the level runs and the player can move.
typedef struct p2sr_level_start_event_t {
	uint32_t    m_size;
	const char* m_map;
	int32_t     m_tick;
} p2sr_level_start_event_t;

// the level ended: map change, disconnect or quit to menu.
typedef struct p2sr_level_end_event_t {
	uint32_t    m_size;
	const char* m_map;
	int32_t     m_tick;
} p2sr_level_end_event_t;

// the game's own challenge mode timer started.
typedef struct p2sr_cm_timer_start_event_t {
	uint32_t m_size;
	int32_t  m_tick;
} p2sr_cm_timer_start_event_t;

// the game's own challenge mode timer stopped.
typedef struct p2sr_cm_timer_stop_event_t {
	uint32_t    m_size;
	int32_t     m_tick;
	int32_t     m_ticks;     // the time the game's timer counted, in ticks
	p2sr_bool_t m_finished;  // true when the chamber was completed
} p2sr_cm_timer_stop_event_t;

// a player spawned.
typedef struct p2sr_player_spawn_event_t {
	uint32_t m_size;
	int32_t  m_player;
	int32_t  m_tick;
} p2sr_player_spawn_event_t;

// the level restarted, any way (restart_level, the CM restart, instant restart).
typedef struct p2sr_restart_event_t {
	uint32_t    m_size;
	const char* m_map;
	int32_t     m_tick;
} p2sr_restart_event_t;

// a demo recording started, the client's or another tool's.
typedef struct p2sr_demo_start_event_t {
	uint32_t    m_size;
	const char* m_name;  // the name given to record, as the game knows it
	int32_t     m_tick;
} p2sr_demo_start_event_t;

// a demo recording stopped.
typedef struct p2sr_demo_stop_event_t {
	uint32_t    m_size;
	const char* m_name;
	int32_t     m_ticks;  // ticks recorded
} p2sr_demo_stop_event_t;

// the player switched between run and practice mode.
typedef struct p2sr_mode_changed_event_t {
	uint32_t        m_size;
	p2sr_run_mode_t m_mode;
	p2sr_run_mode_t m_previous;
} p2sr_mode_changed_event_t;

// once per rendered frame, after the game state was refreshed. This is the
// per-frame hook: keep the listener cheap (no allocation, no disk, no
// waiting), because the whole game waits for it.
typedef struct p2sr_frame_event_t {
	uint32_t                 m_size;
	float                    m_frame_time;  // seconds since the previous frame
	uint64_t                 m_frame;       // frames since the client started
	const p2sr_game_state_t* m_state;       // the current game state; never null
	uint32_t                 m_reserved;    // always 0; keeps the layout equal on every compiler
} p2sr_frame_event_t;

// an entity received an input on the server, e.g. a trigger firing. Only
// available where the server runs in this process.
typedef struct p2sr_entity_input_event_t {
	uint32_t    m_size;
	const char* m_target_name;  // the receiving entity's targetname; may be empty
	const char* m_class_name;   // the receiving entity's class name
	const char* m_input_name;   // e.g. "Trigger"
	const char* m_parameter;    // the input's parameter; empty when none
	int32_t     m_tick;
} p2sr_entity_input_event_t;

// a player placed a portal.
typedef struct p2sr_portal_placed_event_t {
	uint32_t      m_size;
	int32_t       m_player;
	int32_t       m_portal;  // 0 primary (blue or purple), 1 secondary (orange or red)
	p2sr_vector_t m_position;
	int32_t       m_tick;
} p2sr_portal_placed_event_t;

// a player touched the challenge mode end flags.
typedef struct p2sr_cm_flags_event_t {
	uint32_t m_size;
	int32_t  m_player;
	int32_t  m_tick;
} p2sr_cm_flags_event_t;

// one of the client's timers started a run (1.1). The client's timers count
// in game ticks, so loads and pauses add nothing; they are what the HUD shows
// and the store records, unlike the game's own cm_timer events.
typedef struct p2sr_timer_start_event_t {
	uint32_t     m_size;
	p2sr_timer_t m_timer;     // a P2SR_TIMER_* value
	const char*  m_map;       // the chamber, or the category's first map
	const char*  m_category;  // "cm" or "fullgame:<id>", e.g. "fullgame:sp"
	int32_t      m_tick;      // the game tick the run started on
} p2sr_timer_start_event_t;

// the running timer split (1.1).
typedef struct p2sr_timer_split_event_t {
	uint32_t     m_size;
	p2sr_timer_t m_timer;
	const char*  m_name;     // the split's name as the client stores it
	int32_t      m_index;    // 0 for the run's first split
	int32_t      m_ticks;    // the run's time at the split
	int32_t      m_segment;  // this segment's time, in ticks
	p2sr_bool_t  m_trigger;  // true when a split trigger fired it; false for a fullgame map or chapter split
} p2sr_timer_split_event_t;

// the running timer stopped without finishing: a restart, the level ending,
// a new start or a category change (1.1).
typedef struct p2sr_timer_reset_event_t {
	uint32_t     m_size;
	p2sr_timer_t m_timer;
	int32_t      m_ticks;  // the time when it was reset
} p2sr_timer_reset_event_t;

// the running timer reached the end of its run (1.1). A fullgame finish comes
// after its last segment's split.
typedef struct p2sr_timer_finish_event_t {
	uint32_t     m_size;
	p2sr_timer_t m_timer;
	int32_t      m_ticks;              // the final time; in challenge mode the game's own count
	float        m_interval_per_tick;  // seconds per tick for this run
	double       m_seconds;            // the final time in seconds; at offset 16 on every compiler
} p2sr_timer_finish_event_t;

// ---------------------------------------------------------------------------
// The mod itself.
// ---------------------------------------------------------------------------

typedef struct p2sr_mod_t p2sr_mod_t;

// one loaded mod. The client creates it, fills the "client" fields before
// p2sr_mod_init and keeps it at the same address until the mod is unloaded;
// the mod fills the "mod" fields during p2sr_mod_init. Every function in
// p2sr_api_t takes this pointer first, so the client knows who is calling.
struct p2sr_mod_t {
	uint32_t m_size;  // client: the size of this struct as the client knows it

	const char* m_id;           // client: the mod id from mod.json; valid while loaded
	const char* m_folder;       // client: the mod's own folder, where mod.json and its documents are; read only
	const char* m_data_folder;  // client: a writable folder for this mod's files; created before init; valid while loaded

	uint32_t m_api_version;  // mod: set to P2SR_API_VERSION, the version the mod was built against
	void*    m_context;      // mod: anything; the client never reads it

	// mod, optional: called once before the mod is unloaded (game exit, the
	// mod disabled, or the client shutting down). Remove nothing: the client
	// drops every listener, command, setting, document and value the mod
	// added. Free the mod's own resources and save what it must keep.
	void( P2SR_CALL* m_shutdown )( p2sr_mod_t* mod );
};

// ---------------------------------------------------------------------------
// Callbacks the mod gives the client. Each gets back the context it was
// registered with. All run on the game thread.
// ---------------------------------------------------------------------------

// an event; payload points to the struct named next to the event id.
typedef void( P2SR_CALL* p2sr_event_fn_t )( void* context, p2sr_event_t event, const void* payload );

// a console command. arguments[ 0 ] is the full command name; every
// argument is borrowed for the call.
typedef void( P2SR_CALL* p2sr_command_fn_t )( void* context, int32_t count, const char* const* arguments );

// a setting of this mod changed value (by the player, a profile switch or
// the mod itself).
typedef void( P2SR_CALL* p2sr_setting_fn_t )( void* context, uint32_t setting );

// a UI event bound by name, e.g. data-event-click="refresh(2)" calls the
// handler bound as "refresh" with the argument "2". Arguments are converted
// to text and borrowed for the call.
typedef void( P2SR_CALL* p2sr_ui_event_fn_t )( void* context, int32_t count, const char* const* arguments );

// a demo file starts taking data (1.2): the client calls this once its own
// data is in, for the mod to write the state it starts from.
typedef void( P2SR_CALL* p2sr_demo_data_fn_t )( void* context );

// ---------------------------------------------------------------------------
// Registration structs. The mod fills one, sets m_size = sizeof( the struct )
// and passes it in; the client copies everything, strings included.
// ---------------------------------------------------------------------------

// a console command, registered as "<mod id>_<name>".
typedef struct p2sr_command_info_t {
	uint32_t          m_size;
	const char*       m_name;      // snake_case, without the mod id
	const char*       m_help;      // one sentence shown by help and in completion
	p2sr_command_fn_t m_callback;  // required
	void*             m_context;   // passed to m_callback
} p2sr_command_info_t;

// a console variable, registered as "<mod id>_<name>". For anything the
// player should find in the Settings screen, use a setting instead.
typedef struct p2sr_cvar_info_t {
	uint32_t    m_size;
	const char* m_name;     // snake_case, without the mod id
	const char* m_help;     // one sentence
	const char* m_default;  // the default value as text, e.g. "0" or "1.5"
} p2sr_cvar_info_t;

// a setting shown in the Settings screen under the mod's name and saved with
// the client's config, registered as "<mod id>_<name>".
typedef struct p2sr_setting_info_t {
	uint32_t            m_size;
	const char*         m_name;         // snake_case, without the mod id
	const char*         m_section;      // a section inside the mod's page, e.g. "HUD"; null for none
	const char*         m_label;        // short display name
	const char*         m_description;  // one plain-language sentence; required
	p2sr_setting_type_t m_type;
	double              m_default;       // numeric default (toggle, integer, decimal, key)
	double              m_minimum;       // integer and decimal only
	double              m_maximum;       // integer and decimal only
	const char*         m_default_text;  // text default; null means empty
	p2sr_bool_t         m_per_profile;   // ignored: kept for the struct's layout; every setting has one value
} p2sr_setting_info_t;

// a full-window screen: an RML document the player opens from the Mods
// screen or the mod opens itself.
typedef struct p2sr_screen_info_t {
	uint32_t    m_size;
	const char* m_id;        // snake_case, unique within the mod
	const char* m_document;  // path of the .rml file, relative to the mod folder
	const char* m_title;     // shown in the Mods screen
} p2sr_screen_info_t;

// a HUD element: an RML document drawn over gameplay, which the player can
// move and hide in the HUD editor.
typedef struct p2sr_hud_element_info_t {
	uint32_t    m_size;
	const char* m_id;        // snake_case, unique within the mod
	const char* m_document;  // path of the .rml file, relative to the mod folder
	const char* m_label;     // shown in the HUD editor
	float       m_x;         // default position of the top-left corner, as a fraction of the screen (0 to 1)
	float       m_y;
} p2sr_hud_element_info_t;

// ---------------------------------------------------------------------------
// The client's function table.
// ---------------------------------------------------------------------------

// handles. 0 is never a valid cvar or value; P2SR_INVALID_SETTING is never
// a valid setting.
typedef uint32_t p2sr_cvar_t;
typedef uint32_t p2sr_setting_t;
typedef uint32_t p2sr_value_t;
#define P2SR_INVALID_SETTING 0xFFFFFFFFu

// everything a mod can ask of the client. The client owns the table and
// keeps it valid while the mod is loaded. Functions are appended at the end
// and never move; check P2SR_HAS_FIELD before calling one newer than the
// minor version you build against.
typedef struct p2sr_api_t {
	uint32_t    m_size;            // the size of this table as the client knows it
	uint32_t    m_version;         // the client's P2SR_API_VERSION
	const char* m_client_version;  // the client's version, e.g. "0.1.0"; valid while loaded

	// --- logging ---

	// print a line to the game console as "[p2sr:<mod id>] text" and to the
	// client log. Don't add a trailing newline; the client does. Any thread:
	// lines from other threads are queued and printed on the game thread.
	void( P2SR_CALL* log )( p2sr_mod_t* mod, p2sr_log_level_t level, const char* text );

	// --- events and state ---

	// call listener with context whenever event fires. P2SR_FALSE when the
	// event is unknown, the pair is already added, or the event's listener
	// table is full. A listener may remove itself while it runs.
	p2sr_bool_t( P2SR_CALL* add_listener )( p2sr_mod_t* mod, p2sr_event_t event, p2sr_event_fn_t listener, void* context );
	void( P2SR_CALL* remove_listener )( p2sr_mod_t* mod, p2sr_event_t event, p2sr_event_fn_t listener, void* context );

	// whether the client can fire this event in the current session; a coop
	// guest, for one, can't see server-only events. Can change on map load.
	p2sr_bool_t( P2SR_CALL* event_available )( p2sr_mod_t* mod, p2sr_event_t event );

	// the current game state, refreshed once per tick. The pointer stays the
	// same while the mod is loaded; read it on the game thread only.
	const p2sr_game_state_t*( P2SR_CALL* game_state )( p2sr_mod_t* mod );

	// run or practice mode.
	p2sr_run_mode_t( P2SR_CALL* run_mode )( p2sr_mod_t* mod );

	// --- console commands and variables ---

	// P2SR_FALSE when the name is taken, empty or not snake_case, or the
	// callback is null.
	p2sr_bool_t( P2SR_CALL* add_command )( p2sr_mod_t* mod, const p2sr_command_info_t* info );

	// 0 when the name is taken, empty or not snake_case.
	p2sr_cvar_t( P2SR_CALL* add_cvar )( p2sr_mod_t* mod, const p2sr_cvar_info_t* info );

	// the cvar's current value; 0 or "" for an invalid handle. The text is
	// valid until the cvar changes or the mod is unloaded.
	int32_t( P2SR_CALL* cvar_integer )( p2sr_mod_t* mod, p2sr_cvar_t cvar );
	float( P2SR_CALL* cvar_decimal )( p2sr_mod_t* mod, p2sr_cvar_t cvar );
	const char*( P2SR_CALL* cvar_text )( p2sr_mod_t* mod, p2sr_cvar_t cvar );
	p2sr_bool_t( P2SR_CALL* set_cvar_text )( p2sr_mod_t* mod, p2sr_cvar_t cvar, const char* value );

	// --- settings ---

	// P2SR_INVALID_SETTING when the name is taken or the description is
	// missing. Settings keep their saved value from earlier sessions.
	p2sr_setting_t( P2SR_CALL* add_setting )( p2sr_mod_t* mod, const p2sr_setting_info_t* info );

	// the active profile's value; the type's zero for a wrong type or an
	// unknown handle. Cheap enough for the frame event. The text is valid
	// until the setting changes or the mod is unloaded; never null.
	p2sr_bool_t( P2SR_CALL* setting_toggle )( p2sr_mod_t* mod, p2sr_setting_t setting );
	int32_t( P2SR_CALL* setting_integer )( p2sr_mod_t* mod, p2sr_setting_t setting );
	float( P2SR_CALL* setting_decimal )( p2sr_mod_t* mod, p2sr_setting_t setting );
	int32_t( P2SR_CALL* setting_key )( p2sr_mod_t* mod, p2sr_setting_t setting );
	const char*( P2SR_CALL* setting_text )( p2sr_mod_t* mod, p2sr_setting_t setting );

	// set the active profile's value. P2SR_FALSE for a wrong type, an
	// unknown handle or a value out of range; nothing is clamped.
	p2sr_bool_t( P2SR_CALL* set_setting_toggle )( p2sr_mod_t* mod, p2sr_setting_t setting, p2sr_bool_t value );
	p2sr_bool_t( P2SR_CALL* set_setting_integer )( p2sr_mod_t* mod, p2sr_setting_t setting, int32_t value );
	p2sr_bool_t( P2SR_CALL* set_setting_decimal )( p2sr_mod_t* mod, p2sr_setting_t setting, float value );
	p2sr_bool_t( P2SR_CALL* set_setting_key )( p2sr_mod_t* mod, p2sr_setting_t setting, int32_t value );
	p2sr_bool_t( P2SR_CALL* set_setting_text )( p2sr_mod_t* mod, p2sr_setting_t setting, const char* value );

	// called after one of this mod's settings changed. P2SR_FALSE when the
	// pair is already added or the listener is null.
	p2sr_bool_t( P2SR_CALL* add_setting_listener )( p2sr_mod_t* mod, p2sr_setting_fn_t listener, void* context );
	void( P2SR_CALL* remove_setting_listener )( p2sr_mod_t* mod, p2sr_setting_fn_t listener, void* context );

	// --- UI ---

	// register a screen. P2SR_FALSE when the id is taken or the document
	// doesn't load (the reason is logged). The client still returns
	// P2SR_TRUE without drawing anything when the UI is unavailable.
	p2sr_bool_t( P2SR_CALL* add_screen )( p2sr_mod_t* mod, const p2sr_screen_info_t* info );
	p2sr_bool_t( P2SR_CALL* open_screen )( p2sr_mod_t* mod, const char* id );
	void( P2SR_CALL* close_screen )( p2sr_mod_t* mod, const char* id );

	// register a HUD element; it starts visible at its saved or default
	// position. P2SR_FALSE when the id is taken or the document doesn't load.
	p2sr_bool_t( P2SR_CALL* add_hud_element )( p2sr_mod_t* mod, const p2sr_hud_element_info_t* info );
	void( P2SR_CALL* remove_hud_element )( p2sr_mod_t* mod, const char* id );

	// hide or show the element; the player can still hide it in the HUD editor.
	p2sr_bool_t( P2SR_CALL* set_hud_element_visible )( p2sr_mod_t* mod, const char* id, p2sr_bool_t visible );

	// publish a value the mod's documents bind to as {{ <mod id>.<name> }}.
	// text_capacity is the largest text in bytes, terminating zero included
	// (TEXT only; the client keeps a buffer that size). 0 when the name is
	// taken or invalid.
	p2sr_value_t( P2SR_CALL* add_value )( p2sr_mod_t* mod, const char* name, p2sr_value_type_t type, uint32_t text_capacity );

	// change a published value. The UI redraws only what changed, at most
	// once per frame, so calling these from the frame event is fine; nothing
	// allocates. Text longer than the capacity is cut at a UTF-8 boundary.
	// P2SR_FALSE for a wrong type or an unknown handle.
	p2sr_bool_t( P2SR_CALL* set_value_toggle )( p2sr_mod_t* mod, p2sr_value_t value, p2sr_bool_t toggle );
	p2sr_bool_t( P2SR_CALL* set_value_integer )( p2sr_mod_t* mod, p2sr_value_t value, int32_t integer );
	p2sr_bool_t( P2SR_CALL* set_value_decimal )( p2sr_mod_t* mod, p2sr_value_t value, float decimal );
	p2sr_bool_t( P2SR_CALL* set_value_text )( p2sr_mod_t* mod, p2sr_value_t value, const char* text );

	// handle an event from the mod's documents (data-event-click="name(...)").
	// P2SR_FALSE when the name is taken or the handler is null.
	p2sr_bool_t( P2SR_CALL* add_ui_event )( p2sr_mod_t* mod, const char* name, p2sr_ui_event_fn_t handler, void* context );

	// a short message in the corner. The text is copied.
	void( P2SR_CALL* toast )( p2sr_mod_t* mod, const char* text, p2sr_toast_t kind );

	// --- storage ---

	// store text under a key in the mod's own key/value store, kept with the
	// run history. Writes are queued; the game never waits on disk. A null
	// value removes the key. Keys are at most 64 bytes, values 4096.
	p2sr_bool_t( P2SR_CALL* store_set )( p2sr_mod_t* mod, const char* key, const char* value );

	// copy the value stored under key into buffer (always zero-terminated
	// when capacity > 0, cut if too long). Returns the value's full length in
	// bytes without the zero, or -1 when the key is missing. Reads a cache, so
	// it never waits on disk.
	int32_t( P2SR_CALL* store_get )( p2sr_mod_t* mod, const char* key, char* buffer, uint32_t capacity );

	// --- timers (1.1) ---

	// the timer's time in ticks: live while it runs, the final time once
	// finished, 0 when idle or unknown. Cheap; fine in the frame event.
	int32_t( P2SR_CALL* timer_ticks )( p2sr_mod_t* mod, p2sr_timer_t timer );

	// one short line about the mod's state, shown next to it on the Mods page
	// and in p2sr_status (e.g. "connected to localhost:16834"). Copied; null
	// or "" clears it.
	void( P2SR_CALL* set_status )( p2sr_mod_t* mod, const char* text );

	// --- demo data (1.2) ---
	//
	// A mod's own data in the demos the game records, in the speedrun
	// moderators' Plugin Demo Data format: the client writes each message
	// under the mod's name, lists the mod's library with its hash in the
	// demo's loaded-plugin record and signs the demo for it. The mod never
	// writes into a demo itself.

	// claim the name the moderators assigned the mod for its demo data: 1
	// to 16 printable ASCII bytes, case-sensitive. format_version is the
	// version of the mod's own data layout, written with every message. A
	// name is bound to the mod's library for the session and a mod has one.
	// P2SR_FALSE for an invalid or reserved name ("SAR", the client's
	// "P2SR"), one another library has, or a mod that has one already.
	p2sr_bool_t( P2SR_CALL* register_demo_data )( p2sr_mod_t* mod, const char* name, uint8_t format_version );

	// write one message of data (at most P2SR_DEMO_DATA_MAX bytes, copied)
	// into the demo being recorded, at its current tick. While a level loads
	// the demo can't take data: the message waits and goes in once it can.
	// P2SR_FALSE without a name, without a recording, or for too much data.
	p2sr_bool_t( P2SR_CALL* write_demo_data )( p2sr_mod_t* mod, const void* data, uint32_t size );

	// called whenever a demo file starts taking data (a recording has one
	// file per level), after the client's own data. Null removes it.
	void( P2SR_CALL* set_demo_data_callback )( p2sr_mod_t* mod, p2sr_demo_data_fn_t callback, void* context );

	// whether the game is recording a demo.
	p2sr_bool_t( P2SR_CALL* demo_recording )( p2sr_mod_t* mod );
} p2sr_api_t;

// the most bytes one write_demo_data message takes (1.2).
#define P2SR_DEMO_DATA_MAX 2000u

// ---------------------------------------------------------------------------
// The entry point every native mod exports:
//
//   P2SR_MOD_EXPORT p2sr_bool_t P2SR_CALL p2sr_mod_init( const p2sr_api_t* api, p2sr_mod_t* mod )
//   {
//       if( !P2SR_API_COMPATIBLE( api->m_version, P2SR_API_VERSION ) )
//           return P2SR_FALSE;
//       mod->m_api_version = P2SR_API_VERSION;
//       ...register listeners, commands, settings, documents and values...
//       return P2SR_TRUE;
//   }
//
// Called once on the game thread after the library loads, before the first
// frame. Keep the api pointer: it stays valid until m_shutdown returns.
// Return P2SR_FALSE to refuse to load (log why first); the client then
// drops whatever the mod registered and unloads it without calling
// m_shutdown.
// ---------------------------------------------------------------------------

typedef p2sr_bool_t( P2SR_CALL* p2sr_mod_init_fn_t )( const p2sr_api_t* api, p2sr_mod_t* mod );

// the exported name the client looks up.
#define P2SR_MOD_INIT_NAME "p2sr_mod_init"

#ifdef __cplusplus
}
#endif

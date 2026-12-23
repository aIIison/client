#pragma once

#include "abi.h"
#include "assets/asset_mounts.h"
#include "bridge_logic.h"
#include "callback.h"
#include "console_capture.h"
#include "console_commands.h"
#include "coop_logic.h"
#include "demo_player.h"
#include "world/player_model.h"
#include "demo_recorder_data.h"
#include "detour.h"
#include "events.h"
#include "frame_metrics.h"
#include "game_state.h"
#include "robot.h"
#include "held_buttons.h"
#include "held_input.h"
#include "aliases.h"
#include "key_releases.h"
#include "world/map_entities.h"
#include "mod_console.h"
#include "online_guest.h"
#include "world/world_draw.h"
#include "world/world_view.h"
#include "hook.h"
#include "interfaces/entity_field.h"
#include "portal2_context.h"
#include "save_redirect.h"
#include "savestate_service.h"
#include "world/scene_depth.h"
#include "steam_user.h"

#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <string>
#include <thread>

namespace p2sr {

	namespace game {
		struct engine_signatures_t;
	}

	namespace sdk {
		class CDemoRecorder;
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

	// the engine bridge: fires every event in core/events.h at the engine
	// moments they describe and refreshes the game_state_t snapshot once per
	// frame, on the game thread. it also registers the core's console
	// commands, p2sr_status and p2sr_debug_events.
	//
	// the core loads before the engine, so install( ) starts a watcher
	// thread that waits for the client module and hooks its
	// FrameStageNotify; the first call of that hook, on the game thread,
	// installs everything else. each piece fails closed: an event whose hook
	// is missing stays unavailable (Events::available) and the reason is
	// listed in p2sr_status, and nothing else is affected. events only the
	// server sees are unavailable on a coop guest.
	class EngineBridge {
	public:
		static constexpr std::uint32_t poll_interval_ms{ 50 };
		static constexpr std::uint32_t give_up_after_ms{ 10 * 60 * 1000 };
		static constexpr std::size_t   max_problems{ 16 };

		using status_fn_t = void ( * )( void* context, print_fn_t print, void* print_context );

		~EngineBridge( );
		EngineBridge( )                                = default;
		EngineBridge( const EngineBridge& )            = delete;
		EngineBridge& operator=( const EngineBridge& ) = delete;

		// events and state belong to the client and outlive the bridge.
		// status prints p2sr_status; it is called on the game thread.
		bool install( Events& events, game_state_t& state, status_fn_t status, void* status_context );

		// what `record` does, but to any path: `record` refuses ':' and '..',
		// so it can only write inside the game folder, and the client keeps
		// its demos outside it. path has no extension; the recorder
		// adds .dem. game thread only. false when the recorder isn't hooked,
		// a demo records or plays already, or the client refuses (its reason
		// goes to the console).
		bool start_recording( const char* path );

		// a folder the engine may write to: the file system only writes under a
		// search path. added at the tail under the "P2SR_DEMOS" id, so the
		// game's own files are always found first; removed with the hooks.
		bool allow_writes_to( const char* folder );

		// run saves, docs/re/practice.md: from now on the game's own
		// save and load keep the client's run saves (vault_save_name,
		// container_ride_save_name) in run_saves instead of the game's save
		// folder; every other file keeps its name. the folder becomes a
		// search path of its own ("P2SR_SAVES", at the tail), since the file
		// system writes only under one. game thread, once the engine is up
		// (from the first frame event on); false, with the reason in
		// p2sr_status, when the file system or its slots aren't found on
		// this OS.
		bool redirect_saves( const char* run_saves );

		// the redirect's file system slots are known on this OS.
		bool save_redirect_supported( ) const noexcept;

		// modpacks (docs/re/modpacks.md): the file system's VPK list
		// and the material system's reloads, reached once the engine is up
		// (from the first frame event on). null when the file system or the
		// material system wasn't found, or before the engine is up; the
		// slots' absence on an OS is asset_mounts_supported. game thread only.
		AssetMounts* asset_mounts( );

		// the modpack slots are known on this OS.
		bool asset_mounts_supported( ) const noexcept;

		// stops the current recording, whoever started it; nothing when none runs.
		void stop_recording( );

		// instant savestates (savestate_service.h): a save or load of
		// slot (0 to savestates::slot_limit - 1) at the start of a later
		// frame; done runs once it did, on the game thread. the bridge's own
		// level and challenge mode timer tracking come back with a load.
		// false when one is waiting already or they aren't available.
		bool request_savestate( savestate_op_t op, std::size_t slot, savestate_done_fn_t done, void* context ) {
			return m_savestates.request( op, slot, done, context );
		}

		bool instant_savestates( ) const noexcept {
			return m_savestates.available( );
		}

		const char* instant_savestates_problem( ) const noexcept {
			return m_savestates.problem( );
		}

		// a console command line, run at the engine's own point in the frame
		// as if typed into the console. game thread only; false before the
		// engine is up.
		bool run_command( const char* command );

		// plays a sound file under sound/ ("ui/menu_focus.wav") the way the
		// stock menus do: on the local player, through the engine's sound
		// system and its master volume, never into a demo (the menus'
		// sounds). volume 0 to 1. game thread only; false before the
		// engine's sound interface is reached.
		bool play_ui_sound( const char* file, float volume );

		// the engine's sound interface was found.
		bool ui_sound_available( ) const noexcept {
			return m_interfaces.engine_sound( ) != nullptr;
		}

		// the menus' sounds play while the game is paused; without
		// it one asked for while paused plays when the game resumes.
		bool ui_sound_plays_paused( ) const noexcept {
			return m_find_sound != nullptr;
		}

		// lets go of the player's held key buttons (held_buttons.h; "-moveleft"
		// with no key number, whichever keys hold it): after a demo stops, and when Solo Co-op's
		// Switch robot key hands the controls over. the number of
		// buttons let go of.
		std::size_t release_buttons( );

		// a console command of a feature, kept in the bridge's own registry
		// so it goes with the bridge's commands at the game's shutdown. game
		// thread, once the bridge reached the console (from the first frame
		// event on); false before that or when the console is out of reach.
		bool add_command( const char* name, const char* help, ConsoleCommandRegistry::callback_fn_t callback );

		// an engine console variable to read; null when the console or the
		// variable isn't there. game thread, from the first frame event on.
		const con_var_t* find_variable( const char* name ) const;

		// one listener for every console variable set on the game thread
		// from now on (the run badge's rules), through the console's
		// global change callback; null stops. game thread, from the first
		// frame event on.
		using variable_fn_t = void ( * )( void* context, const con_var_t* variable );
		void set_variable_listener( variable_fn_t listener, void* context );

		// development commands: every p2sr_debug_* command that
		// changes something asks this first, with its name, and does
		// nothing when it answers false. null: they always act.
		using development_gate_fn_t = bool ( * )( void* context, const char* command );
		void set_development_gate( development_gate_fn_t gate, void* context ) noexcept {
			m_development_gate         = gate;
			m_development_gate_context = context;
		}

		// a development command's effect is on: the debug drawing, a debug
		// drive or the client player's view.
		bool development_on( ) const noexcept {
			return m_debug_draw || m_debug_drive.m_player >= 0 || m_client_view_slot >= 0;
		}

		// puts the engine's sv_cheats_flagged back to 0, which only sv_cheats
		// going on sets (and connect and disconnect clear): while it is 1 the
		// match session's cheat mark comes back every frame
		// (docs/re/coop.md). call it only where this game runs the server
		// with sv_cheats off. true when it reads 0 afterwards.
		bool clear_cheats_flagged( );

		// the engine's console (VEngineCvar007), for wrapping one of the
		// game's own commands (CommandWrap); null before the bridge reached it.
		sdk::ICvar* cvar( ) const noexcept {
			return m_interfaces.cvar( );
		}

		// the console's output from the first frame on: every line
		// the game's console gets. null when the capture couldn't install
		// (p2sr_status says why). any thread may read it.
		ConsoleLog* console_log( ) noexcept {
			return m_console_capture.installed( ) ? m_console_capture.log( ) : nullptr;
		}

		// every console command and variable, for the console's completion;
		// false before the console is reached or when the command list isn't
		// known on this OS. game thread only; when the console opens, never
		// per frame.
		bool visit_console_commands( console_command_visit_fn_t visit, void* context ) const {
			return p2sr::visit_console_commands( m_interfaces.cvar( ), visit, context );
		}

		// the game's own completion of a command's arguments; game
		// thread only, when the typed line changes.
		bool visit_command_arguments( const char* line, console_argument_visit_fn_t visit, void* context ) const {
			return !m_hooks_removed && p2sr::visit_command_arguments( m_interfaces.cvar( ), line, visit, context );
		}

		// a console variable's value as text; null for a command, an unknown
		// name, or before the console is reached. game thread only.
		const char* console_variable( const char* name ) const;

		// whether a module other than the core is a Source server plugin
		// (SAR, say). it walks the module list: for map loads, never per frame.
		bool server_plugins_loaded( ) const;

		// whether the module at base is a Source server plugin: one that isn't
		// the core and answers CreateInterface for ISERVERPLUGINCALLBACKS. it
		// reads the module's exports, never the disk.
		static bool server_plugin( std::uintptr_t base ) noexcept;

		// whether the developer console is open (IVEngineClient::Con_IsVisible);
		// false before the engine is there. game thread only.
		bool console_visible( ) const noexcept;

		// the 64-bit Steam ID the game runs as: the signed-in account from
		// the Steam API (steam_account_id( )), else the local player's
		// account in player_info_t once a map is loaded; 0 when neither can
		// be read. game thread only.
		std::uint64_t local_steam_id( ) const noexcept;

		// the signed-in account from the Steam API alone
		// (docs/re/steam_user.md): known from the first frames at the main
		// menu once the game initialised Steam; 0 before, without the Steam
		// API's exports, or after the hooks are out. game thread only.
		std::uint64_t steam_account_id( ) const noexcept {
			return m_hooks_removed ? 0 : m_steam_user.steam_id( );
		}

		// plays a demo from anywhere, the user data folder included: playdemo
		// takes an absolute path (docs/re/engine_events.md). false while a
		// demo records, before the engine is there, or for a path that isn't
		// a .dem the console line can carry. game thread only.
		bool play_demo( const char* path );

		// the demo player as the demo start fix needs it
		// (demo_player.h); null before the engine is there, after the hooks
		// are out, or when it isn't known on this OS (p2sr_status says why).
		// game thread only.
		// the recorder's custom data and the variables a demo is recorded
		// with, for the demo stamps; null before the engine is there,
		// after the hooks came out, or where the recorder's slot isn't known.
		DemoRecorderData* demo_recorder_data( ) noexcept {
			return m_demo_recorder_data.installed( ) && !m_hooks_removed ? &m_demo_recorder_data : nullptr;
		}

		// told of every demo file the engine opens for data and closes;
		// kept from before the recorder is hooked.
		void set_demo_file_listener( const DemoRecorderData::file_listener_t& listener ) noexcept {
			m_demo_recorder_data.set_file_listener( listener );
		}

		// the ghost's player model (player_model.h), as the player in
		// control looks; with no pose it goes. false when it can't be drawn
		// (p2sr_status says why). game thread only.
		bool show_ghost_model( const player_pose_t* pose );

		// it shows the game's own model, as the player's wasn't known.
		bool ghost_model_default( ) const noexcept {
			return m_player_model.uses_default( );
		}

		DemoPlayer* demo_player( ) noexcept {
			return m_demo_player.installed( ) && !m_hooks_removed ? &m_demo_player : nullptr;
		}

		// how many demos played to their own end (DemoPlayer::ends).
		std::uint32_t demo_ends( ) noexcept {
			const DemoPlayer* player = demo_player( );
			return player ? player->ends( ) : 0;
		}

		// the command bound to an engine key code (ButtonCode_t), as
		// IVEngineClient::Key_BindingForKey answers it: the engine's own
		// string, valid until the bind changes. null for no bind, a code out
		// of range, or before the engine is there. game thread only; for
		// screens that read the binds when they open, and for a key that went up.
		const char* key_binding( std::int32_t code ) const noexcept;

		// what the console alias named name runs, the engine's own
		// string: null for no such alias, or when the alias list wasn't found
		// (p2sr_status says why). game thread only.
		const char* alias_value( std::string_view name ) const noexcept;

		// the keys that went up since the last frame.
		KeyReleases& key_releases( ) noexcept {
			return m_key_releases;
		}

		// the material system's current video mode: the size, whether the
		// game runs windowed, and whether that window has no border. false
		// before the engine is there or when the material system wasn't
		// found (p2sr_status says so). game thread only; never per frame.
		bool video_mode( std::int32_t& width, std::int32_t& height, bool& windowed, bool& borderless ) const noexcept;

		// the engine's world-to-screen matrix and the screen size in pixels;
		// false before the engine is there. game thread only.
		bool view( view_matrix_t& matrix, float& width, float& height ) const noexcept;

		// shapes drawn in the world every frame until cleared (world_draw.h);
		// they reach the screen through lines, which the UI draws. set it
		// before install( ); null draws nothing.
		WorldDraw& world_draw( ) noexcept {
			return m_world_draw;
		}

		void set_screen_lines( ScreenLines* lines ) noexcept {
			m_screen_lines = lines;
		}

		// the UI's drawer for the world overlay against the scene's depth
		// (scene_depth.h), called on the render thread. set it before
		// install( ); without it the overlay is drawn whole.
		void set_scene_draw( SceneDepth::draw_fn_t draw, void* context ) noexcept {
			m_scene_depth.set_draw( draw, context );
		}

		// a game test run (-p2sr_test): the game never copies a config
		// it writes into the player's Steam Cloud. set it before install( ).
		void keep_config_out_of_cloud( ) noexcept {
			m_keep_config_out_of_cloud = true;
		}

		// the mod API's console (mods/mod_loader.h): mod commands and cvars,
		// registered once the bridge reached the console. it lives as long as
		// the bridge.
		mods::ModConsole& mod_console( ) noexcept {
			return m_mod_console;
		}

		// moves a player on the server: player 0 is the local player (blue),
		// 1 the partner. null arguments keep that part. false when the server
		// doesn't run in this process (a coop guest), the player isn't there,
		// or the slot is unknown. it changes gameplay: only practice_only
		// features may call it, and they check the mode, not this. game
		// thread only.
		bool teleport( std::int32_t player, const vector_t* position, const vector_t* angles,
		               const vector_t* velocity );

		// a player put at a position with a velocity: the server's
		// SetAbsOrigin and SetAbsVelocity, which keep its interpolation, so
		// a placement every tick draws smoothly where teleport stands it
		// still for two ticks. Angles go through teleport with no position.
		// Refused where teleport is, or when either function wasn't found.
		bool place_player( std::int32_t player, const vector_t& position, const vector_t& velocity );

		// sets the counter of one of the server's global states, which a
		// changelevel keeps (the coop dialogue flags the progress reset
		// clears). false when the server doesn't run in this process
		// (a coop guest), the state doesn't exist, or the functions weren't
		// found. game thread only.
		bool set_server_global( const char* name, std::int32_t counter );

		// one of the server's entities by its index (its edict), as a
		// teleport of it needs to find it: false for none, or when the
		// server doesn't run in this process (a coop guest). a portal's
		// linkage group, number and state, a portal gun's linkage group and
		// a player's weapon come with it, from the fields' names in
		// their data maps. game thread only.
		bool server_entity( std::int32_t index, server_entity_t& entity ) const noexcept;

		// the value of the field called field in the data map (base classes
		// included) of the server entity at index
		// (docs/re/entity_fields.md), dotted for one inside a structure
		// (m_PortalLocal.m_hTractorBeam): an integer, boolean, short or
		// character widened, a float rounded to a whole number, a handle its
		// entity's index, -1 once that is gone. false for no
		// entity, no such field, a field of another type, or a server that
		// doesn't run in this process (a coop guest). no hook and no
		// signature. game thread only; each class's field is looked up once and
		// kept, so a call never allocates or searches.
		bool server_entity_field( std::int32_t index, const char* field, std::int64_t& value ) const noexcept;

		// the gel on the world's surface straight under place, within a
		// hull's height (docs/re/paint.md): power is the engine's
		// paint power with the most texels there (0 bounce, 2 speed, 3
		// portal), 4 for bare. the engine's own query, as the player's
		// movement asks it; no hook. false when it isn't known on this OS or
		// the server doesn't run in this process (a coop guest). game thread
		// only.
		bool paint_at( const vector_t& place, std::int32_t& power ) const noexcept;

		// the box mins to maxs moved from one place to another through the
		// server's world, against what stops a player
		// (docs/re/traces.md). with only, it meets just the count entities
		// whose indices are listed (none for a count of 0), and neither the
		// world nor static props; with only null it meets everything but the
		// entity skip, or for a count over 0 every entity but skip and neither
		// of those two. false, and out untouched, when the engine's trace
		// isn't known on this OS or the server doesn't run in this process
		// (a coop guest). no hook, never allocates. game thread only.
		bool sweep( const vector_t& from, const vector_t& to, const vector_t& mins, const vector_t& maxs,
		            const std::int32_t* only, std::size_t count, std::int32_t skip, sweep_t& out ) const noexcept;

		// whether the game's movement lets one robot block the other
		// (docs/re/traces.md): off only while the server's
		// portal_use_player_avoidance is on, which no map changes. true
		// when the variable isn't there.
		bool players_collide( ) const noexcept;

		// moves one of the server's entities as ent_teleport does
		// (CBaseEntity::Teleport, which moves a physics object too): null
		// arguments keep that part. false as teleport. it changes gameplay:
		// only practice_only features may call it. game thread only.
		bool move_entity( std::int32_t index, const vector_t* position, const vector_t* angles,
		                  const vector_t* velocity );

		// a feature's inputs for one player (0 the local player, 1 the
		// partner) in place of the ones its client sends
		// (docs/re/input_hud.md): every command the server receives for that
		// player goes through source first. a null source gives the player
		// its own inputs back. false, and nothing set, when the player isn't
		// 0 or 1 or the server's ProcessUsercmds isn't hooked (a coop guest's
		// server isn't in this process, so nothing reaches it there either).
		// it changes gameplay: only practice_only features may call it. game
		// thread only; the source is cleared when the bridge is removed.
		bool set_command_source( std::int32_t player, command_source_fn_t source, void* context ) noexcept;

		// a player's (0, 1) view angles on this client, as the client's next
		// command takes them, its view shows them and, in split screen, the
		// other player sees its model aim: either split-screen
		// player, or the one player outside split screen. false otherwise,
		// or without the engine's client. it changes what the player's
		// client sends: only practice or test features may call it. game
		// thread only.
		bool set_view_angles( std::int32_t player, const vector_t& angles ) noexcept;

		// what this client has for a player's (0, 1) view: its own view
		// angles, the same players as set_view_angles; and the eye angles
		// the server sent for its entity. false when not known.
		bool client_view( std::int32_t player, vector_t& angles ) noexcept;
		bool sent_eye_angles( std::int32_t player, vector_t& angles ) noexcept;

		// the eye and the view (pitch, yaw) this client last drew a player's
		// (0, 1) view from, out of its world-to-screen matrix: what the
		// screen shows, the client's own smoothing included. the same players
		// as set_view_angles.
		bool drawn_view( std::int32_t player, vector_t& eye, vector_t& angles ) const noexcept;

		// the view offset (the eye less the origin) of the player the game
		// state shows as m_player (docs/re/view_offset.md): the
		// server's m_vecViewOffset for a player it runs, the client's
		// networked one for a coop guest, a slot read the guest's way
		// (p2sr_debug_client_player) or a demo's recording player. false when
		// not known. read only when asked, nothing per tick. game thread only.
		bool player_view_offset( vector_t& offset ) noexcept;

		// the ticks the challenge mode timer has counted this attempt, as of
		// the last server tick; -1 when it isn't running or isn't known.
		std::int32_t cm_timer_ticks( ) const noexcept {
			return m_cm_timer.ticks( );
		}

		// a level's run starts no earlier than this server tick from now on:
		// later than any for until it is known, -1 for when the game says.
		// nothing where the game's start isn't found. game thread only.
		void set_run_start( std::int32_t tick ) noexcept;

		// and it hasn't started yet, so there is no timer either.
		bool run_start_waits( ) const noexcept {
			return m_run_start.waits( );
		}

		// one player (0 blue, 1 orange) as the server had it at its last
		// tick, whichever of them the keyboard plays (the game state names
		// them from the controlled one's side): m_known is false when that
		// player isn't there, the slot is unknown or the server doesn't run
		// in this process. game thread only.
		player_state_t server_player( std::int32_t player ) const noexcept {
			return m_server_active && ( player == 0 || player == 1 ) ? m_server_players[ player ] : player_state_t{ };
		}

		// the server's entities that have a collision box or outputs
		// (map_entities.h), for the trigger view's map triggers. it
		// walks every entity: once per level, never per frame. false, with
		// the reason, when the server doesn't run in this game (a coop
		// guest, the menu) or the fields aren't known on this OS. game thread
		// only.
		bool map_entities( map_entities_t& entities, const char*& reason ) const;

		// what may hurt a robot of the server: its m_takedamage, 0 for nothing
		// (docs/re/map_triggers.md, "Chapter setups"). a spawn sets it afresh.
		// false when the server doesn't run here or the field isn't found.
		// game thread only.
		bool set_player_damage( std::int32_t player, std::uint8_t mode );

		// a chapter run's setups on the server's local player,
		// as srconfigs gives them through SAR: betsrighter sets
		// m_takedamage to 0 (no damage), the crouch fly sets m_flGravity to
		// the smallest normal float. both are found by name in the player's
		// data map (docs/re/map_triggers.md, "Chapter setups"). false, with
		// why, when the server doesn't run here or a field isn't found.
		// game thread only.
		bool give_chapter_setup( bool betsrighter, bool fly, const char*& why );

		// starts a challenge mode run of the chamber the way the game's own
		// challenge mode menu does: an offline match session with
		// options/play challenge, which loads the map and turns challenge
		// mode on (docs/re/engine_events.md). while a map runs it leaves
		// the map first and starts the chamber at the menu, a few frames
		// later: leaving a map ends the session. game thread only;
		// false when that path wasn't found (p2sr_status says why) or map
		// is empty.
		bool start_challenge_mode( const char* map );

		// a coop map started outside the game's challenge mode session
		// (Solo Co-op, changelevel) gets the challenge mode end flags only if
		// sv_bonus_challenge is on before the server's level init spawns
		// them, and a fresh load turns it off while a load from inside a
		// level keeps the last value. every level init of map sets
		// it to challenge just before the original runs; nullptr or "" ends
		// that. game thread only.
		void challenge_at_level_init( const char* map, bool challenge ) noexcept;

		// start_challenge_mode can run.
		bool can_start_challenge_mode( ) const noexcept {
			return m_start_single_player && !m_hooks_removed;
		}

		// coop (docs/re/coop.md): the partner as the detection channel
		// knows it, and its coop protocol (0 unless it runs P2SR).
		// the robot the player controls in coop; none otherwise.
		robot_t robot( ) const noexcept;

		// the splitscreen player the keyboard and mouse play: 0 or 1.
		std::int32_t controlled_slot( ) const noexcept;

		// Solo Co-op's second splitscreen player (orange) on the coop
		// scoreboard (docs/re/coop.md, "The second player's name"):
		// the game names it from the name2 setting once it is in the game.
		// name renames it; null gives name2 back the value it had. while it is
		// renamed, name2 isn't saved to the game's config. false when name2
		// isn't there or the name has nothing printable. game thread only.
		bool name_second_player( const char* name );

		coop_partner_t coop_partner( ) const noexcept {
			return m_coop.partner( );
		}

		// the portal gun the local player holds, as the client's
		// networked fields show it: in single player and coop, host and
		// guest; in split screen, slot's robot (0 blue, 1 orange), so each
		// view shows its own. the stock crosshair's portal
		// indicators read the same fields.
		struct portal_gun_t {
			bool m_held;           // the active weapon is a portal gun
			bool m_can_fire[ 2 ];  // blue (primary), orange (secondary)
			bool m_placed[ 2 ];    // that portal is on a wall
		};

		// false, out cleared, outside a map or when the fields weren't found.
		bool portal_gun( std::int32_t slot, portal_gun_t& out ) const noexcept;

		// whether the game draws its own crosshair (docs/re/crosshair.md):
		// what the stock crosshair's ShouldDraw answered when the HUD last
		// asked, as the HUD shows or hides it. It says no without a local
		// player, while dead or observing someone else, with `crosshair 0`,
		// while the coop radial menu is open, while the client mode hides
		// it, while HUD hide bits hide it and while the loading picture is
		// drawn. false, shown untouched, while it isn't known: the function
		// wasn't found, or the HUD hasn't asked yet. no cost of its own: it
		// reads what the game's own call returned. In split screen each
		// robot's HUD asks its own: slot is whose answer; outside
		// split screen there is one, whatever the slot.
		bool crosshair_drawn( std::int32_t slot, bool& shown ) const noexcept;

		// split screen: whether slot's view (0, 1) was on the screen
		// in the last frame, and its centre, where its crosshair is drawn,
		// in pixels from the whole screen's centre. false outside split
		// screen, for the other robot's view while one is held full screen,
		// and while the views aren't reached (no scene depth call).
		bool split_view_centre( std::int32_t slot, std::int32_t& x, std::int32_t& y ) const noexcept;

		std::int32_t coop_partner_protocol( ) const noexcept {
			return m_coop.protocol( );
		}

		// the connection to the coop partner (read_coop_connection):
		// a few virtual calls on the engine's own net channel, nothing sent.
		// none outside coop. game thread only.
		coop_connection_t coop_connection( ) const;

		// the host's half of the channel: one line for the guest's
		// p2sr_coop_sync, which runs it as "p2sr_coop_sync <line>". false
		// unless this is the host of a guest known to run P2SR and the line
		// is coop_line_safe; a stock guest never gets a command. a handful
		// per attempt, never per frame (its reliable stream). game thread only.
		bool send_coop_sync( const char* line );

		// the guest's half: every sync line from a P2SR host, its arguments
		// after the command name. null stops. game thread only.
		using coop_sync_fn_t = void ( * )( void* context, std::int32_t count, const char* const* arguments );
		void set_coop_sync_listener( coop_sync_fn_t listener, void* context ) noexcept {
			m_coop_sync_listener = listener;
			m_coop_sync_context  = context;
		}

		// the guest's half of the request channel: one line for its
		// P2SR host's p2sr_coop_ask, sent as "cmd p2sr_coop_ask <line>".
		// false unless this is a guest of a host known to run P2SR and the
		// line is coop_line_safe. game thread only.
		bool send_coop_ask( const char* line );

		// the host's half: every request line its guest sent, its arguments
		// after the command name; the host's own console reaches it too.
		// null stops. game thread only.
		void set_coop_ask_listener( coop_sync_fn_t listener, void* context ) noexcept {
			m_coop_ask_listener = listener;
			m_coop_ask_context  = context;
		}

		// a userinfo setting of this player for its P2SR partner (the
		// coop link's PB): setinfo, which the engine sends to the server on
		// every change. false unless the partner is known to run P2SR, so a
		// stock host never gets one; the value must be coop_line_safe. a
		// handful per session (docs/re/coop.md, rule 7). game thread only.
		bool set_coop_setting( const char* name, const char* value );

		// the host's read of its P2SR guest's setting; "" for any other
		// partner, and for a name this client hasn't set itself (the engine
		// would print a developer line). game thread only.
		const char* coop_partner_setting( const char* name ) const;

		// removes every hook and command; safe to call twice. the game's own
		// shutdown already does this while its modules are still loaded.
		void remove( );

		bool installed( ) const noexcept {
			return m_installed;
		}

		bridge_state_t state( ) const noexcept {
			return m_state.load( std::memory_order_acquire );
		}

		// what failed, one line each, for p2sr_status.
		std::size_t problem_count( ) const noexcept {
			return m_problem_count.load( std::memory_order_acquire );
		}

		const char* problem( std::size_t index ) const noexcept {
			return index < problem_count( ) ? m_problems[ index ] : nullptr;
		}

		// the bridge's p2sr_status lines: its state, the events it can't
		// fire, and its problems.
		void print_status( print_fn_t print, void* context ) const;

		// p2sr_trace 0|1 calls trace on the game thread; metrics gets one
		// frame per rendered frame, timed at the frame's first stage, with
		// its input reads and its render stages, on every OS the
		// bridge runs on. both belong to the client and outlive the bridge.
		// call before install( ); null leaves p2sr_trace out.
		using trace_fn_t = void ( * )( void* context, bool enabled );
		void set_frame_trace( FrameMetrics* metrics, trace_fn_t trace, void* context ) noexcept {
			m_metrics       = metrics;
			m_trace         = trace;
			m_trace_context = context;
			m_key_releases.set_frame_trace( metrics );
		}

	private:
		// the game tick the running recording's first tick is.
		std::int32_t recording_first_tick( ) const noexcept;

		// the frame stages Source calls first in every frame and around the
		// frame's rendering (cdll_int.h, ClientFrameStage_t).
		static constexpr int frame_start{ 0 };
		static constexpr int frame_render_start{ 5 };
		static constexpr int frame_render_end{ 6 };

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
		using accept_input_pointer_fn_t = bool( P2SR_THISCALL* )(
		    void* self, const char* input, void* activator, void* caller, const sdk::variant_t* value, int output );
		using coop_start_fn_t          = void( P2SR_THISCALL* )( void* self );
		using portal_placement_fn_t    = void( P2SR_THISCALL* )( void* self );
		using end_touch_fn_t           = void( P2SR_THISCALL* )( void* self, void* other );
		using ui_game_data_fn_t        = void*(P2SR_CDECL*)( );
		using find_sound_fn_t          = void*(P2SR_CDECL*)( const char* sample );
		using start_single_player_fn_t = void( P2SR_THISCALL* )( void* self, const char* map, const char* save,
		                                                         const char* play );
		using process_usercmds_fn_t = void( P2SR_THISCALL* )( void* self, sdk::CUserCmd* commands, int count, int total,
		                                                      int dropped, bool paused );
		using dispatch_user_message_fn_t = bool( P2SR_THISCALL* )( void* self, int type, void* data );
		using should_draw_fn_t           = bool( P2SR_THISCALL* )( void* self );

		static EngineBridge* m_instance;

		// the hooked functions' originals. they outlive remove( ): when
		// another tool hooked on top of ours, our function stays in its chain
		// and must keep forwarding.
		static std::atomic< frame_stage_notify_fn_t >    m_original_frame_stage_notify;
		static std::atomic< client_void_fn_t >           m_original_client_shutdown;
		static std::atomic< client_void_fn_t >           m_original_level_init_post_entity;
		static std::atomic< client_void_fn_t >           m_original_level_shutdown;
		static std::atomic< game_frame_fn_t >            m_original_game_frame;
		static std::atomic< level_init_fn_t >            m_original_level_init;
		static std::atomic< start_recording_fn_t >       m_original_start_recording;
		static std::atomic< stop_recording_fn_t >        m_original_stop_recording;
		static std::atomic< set_signon_state_fn_t >      m_original_set_signon_state;
		static std::atomic< accept_input_fn_t >          m_original_accept_input;
		static std::atomic< accept_input_pointer_fn_t >  m_original_accept_input_pointer;
		static std::atomic< coop_start_fn_t >            m_original_coop_start;
		static std::atomic< portal_placement_fn_t >      m_original_portal_placement;
		static std::atomic< end_touch_fn_t >             m_original_end_touch;
		static std::atomic< process_usercmds_fn_t >      m_original_process_usercmds;
		static std::atomic< dispatch_user_message_fn_t > m_original_dispatch_user_message;
		static std::atomic< should_draw_fn_t >           m_original_crosshair_should_draw;

		static void P2SR_THISCALL_HOOK FrameStageNotify( void* self P2SR_EDX, int stage );
		static void P2SR_THISCALL_HOOK ClientShutdown( void* self P2SR_EDX );
		static void P2SR_THISCALL_HOOK LevelInitPostEntity( void* self P2SR_EDX );
		static void P2SR_THISCALL_HOOK LevelShutdown( void* self P2SR_EDX );
		static void P2SR_THISCALL_HOOK GameFrame( void* self P2SR_EDX, bool simulating );
		static bool P2SR_THISCALL_HOOK LevelInit( void* self P2SR_EDX, const char* map, const char* entities,
		                                          const char* old_level, const char* landmark, bool load_game,
		                                          bool background );
		static int P2SR_THISCALL_HOOK  StartRecording( sdk::CDemoRecorder* self P2SR_EDX, const char* name,
		                                               bool continuously );
		static void P2SR_THISCALL_HOOK StopRecording( sdk::CDemoRecorder* self P2SR_EDX );
		static void P2SR_THISCALL_HOOK SetSignonState( sdk::CDemoRecorder* self P2SR_EDX, int state );
		static bool P2SR_THISCALL_HOOK AcceptInput( sdk::CBaseEntity* self P2SR_EDX, const char* input, void* activator,
		                                            void* caller, sdk::variant_t value, int output );

		// the same, for a game that passes variant_t by a hidden pointer (GCC).
		static bool P2SR_THISCALL_HOOK AcceptInputPointer( sdk::CBaseEntity* self P2SR_EDX, const char* input,
		                                                   void* activator, void* caller, const sdk::variant_t* value,
		                                                   int output );
		static void report_input( sdk::CBaseEntity* self, const char* input, const sdk::variant_t& value );
		static void P2SR_THISCALL_HOOK CoopStart( void* self P2SR_EDX );

		// the wait for a run's start goes by at ten times the speed.
		void                           hurry( bool on ) noexcept;
		static void P2SR_THISCALL_HOOK PortalPlacement( sdk::CProp_Portal* self P2SR_EDX );
		static void P2SR_THISCALL_HOOK EndNodeTouch( void* self P2SR_EDX, void* other );
		static void P2SR_THISCALL_HOOK ProcessUsercmds( void* self P2SR_EDX, sdk::CUserCmd* commands, int count,
		                                                int total, int dropped, bool paused );
		static bool P2SR_THISCALL_HOOK DispatchUserMessage( void* self P2SR_EDX, int type, void* data );
		static bool P2SR_THISCALL_HOOK CrosshairShouldDraw( void* self P2SR_EDX );

		static void P2SR_CDECL StatusCommand( const sdk::CCommand& command );
		static void P2SR_CDECL TraceCommand( const sdk::CCommand& command );
		static void P2SR_CDECL DebugTeleportCommand( const sdk::CCommand& command );
		static void P2SR_CDECL DebugDriveCommand( const sdk::CCommand& command );
		static bool            DebugDriveSource( void* context, std::int32_t tick, player_command_t& command );
		static void P2SR_CDECL DebugProjectCommand( const sdk::CCommand& command );
		static void P2SR_CDECL DebugDrawCommand( const sdk::CCommand& command );
		void                   debug_draw_frame( ) noexcept;

		// asks the development gate; false: the command doesn't act.
		bool                   development_allowed( const char* command ) const;
		static void P2SR_CDECL VariableChanged( void* variable, const char* old_text, float old_value );

		// scene_depth.h's projection: this frame's shapes for its first 3D
		// view, or for each player's view in split screen.
		static screen_frame_t* SceneFrame( void* context, const screen_view_t& area );
		void                   add_debug_commands( );
		static void P2SR_CDECL DebugEventsCommand( const sdk::CCommand& command );
		static void P2SR_CDECL DebugPauseTraceCommand( const sdk::CCommand& command );
		static void            pause_trace_frame( void* context, const frame_event_t& event );
		static void P2SR_CDECL DebugBindsCommand( const sdk::CCommand& command );
		static void P2SR_CDECL DebugVideoModeCommand( const sdk::CCommand& command );
		static void P2SR_CDECL DebugAliasCommand( const sdk::CCommand& command );
		static void P2SR_CDECL DebugEntityFieldCommand( const sdk::CCommand& command );
		static void P2SR_CDECL DebugPaintCommand( const sdk::CCommand& command );
		static void P2SR_CDECL DebugSweepCommand( const sdk::CCommand& command );
		static void P2SR_CDECL ChallengeModeCommand( const sdk::CCommand& command );
		static void P2SR_CDECL CoopHelloCommand( const sdk::CCommand& command );
		static void P2SR_CDECL CoopSyncCommand( const sdk::CCommand& command );
		static void P2SR_CDECL CoopAskCommand( const sdk::CCommand& command );
		static void P2SR_CDECL DebugCoopCommand( const sdk::CCommand& command );
		static void P2SR_CDECL DebugClientPlayerCommand( const sdk::CCommand& command );
		static void P2SR_CDECL ButtonCommand( const sdk::CCommand& command );

		// coop level timing: the game's transition commands, wrapped,
		// and every ConVar change (coop_bridge.cpp).
		static void P2SR_CDECL TransitionVideoCommand( const sdk::CCommand& command );
		static void P2SR_CDECL TransitionFadeoutCommand( const sdk::CCommand& command );
		static void P2SR_CDECL IntroVideoCommand( const sdk::CCommand& command );
		static void P2SR_CDECL ConVarChanged( void* variable, const char* old_text, float old_value );

		// engine_bridge.cpp
		void watch( );
		void add_problem( const char* text ) noexcept;
		void set_state( bridge_state_t state ) noexcept;

		// print_status' line of the events that can't fire right now.
		void print_events_off( print_fn_t print, void* context ) const;

		// the local player's Steam ID from its player info; context is the bridge.
		static std::uint64_t PlayerInfoSteamId( const void* context );

		// bridge_install.cpp: install_game_thread and its steps, in their order.
		void install_game_thread( );
		void connect_game( );
		void install_ui_sound( );
		void add_commands( );
		void connect_variables( );
		void turn_cloud_config_off( );
		void install_client( );
		void hook_client( );
		void hook_levels( );
		void find_single_player_start( );
		void install_server( );
		void hook_level_init( sdk::IServerGameDLL& game_dll );
		void hook_entity_inputs( );
		void hook_portal_placement( );
		void hook_coop_start( );
		void hook_usercmds( );
		void hook_challenge_mode_end( );
		void find_seconds_taken( );
		void find_player_placement( );
		void find_global_states( );
		void check_entity_fields( );
		void install_world( );
		void install_savestates( sdk::IInputSystem* input_system, const char* held_problem );
		void remove_hooks( );
		void update_availability( );

		// the event's hook is in: it can fire.
		void set_hooked( event_t event ) noexcept {
			m_hooked[ static_cast< std::size_t >( event ) ] = true;
		}

		bool hooked( event_t event ) const noexcept {
			return m_hooked[ static_cast< std::size_t >( event ) ];
		}

		// the bridge for a hook to work with; null once the hooks are out.
		static EngineBridge* active( ) noexcept {
			return m_instance && !m_instance->m_hooks_removed ? m_instance : nullptr;
		}

		// bridge_demos.cpp
		void install_demo_recorder( );

		// VFileSystem017, fetched the first time a feature needs it.
		sdk::IFileSystem* file_system( );

		// take out the search paths start_recording and redirect_saves added.
		void remove_demo_search_path( );
		void remove_save_search_paths( );

		// the per-frame and per-tick work.
		void on_frame( );
		void start_pending_challenge( bool at_menu );
		void draw_overlay_without_views( );
		void savestate_frame( bool in_map );
		struct savestate_trackers_t;
		void savestate_loaded( const savestate_trackers_t& trackers );
		void trace_frame( );
		void start_level( bool connected, bool in_game, bool loading );
		void on_stage( int stage );
		void wait_for_guest( bool online, sdk::INetChannelInfo* guest, SavestateService::frame_t& frame );
		void refresh_state( bool connected, bool in_game, bool loading );
		void refresh_players( bool in_game, bool two_players );
		void release_held_buttons( );

		// unkept_only: only those a savestate load didn't keep held.
		std::size_t release_buttons( bool unkept_only );
		void        on_game_frame( );
		void        sample_players( std::int32_t tick );
		void        sample_crouch_fly( std::int32_t number, sdk::CBasePlayer* player, std::int32_t tick );
		void        apply_cm_timer( const cm_timer_change_t& change );

		// whether the run ends as player touches the end flags, and its timer's stop.
		bool run_ended( std::int32_t player ) const noexcept;
		void finish_cm_timer( );

		std::int32_t current_tick( ) const noexcept;
		bool         challenge_mode( ) const noexcept;

		// InitiateSinglePlayerPlay at the menu.
		bool start_challenge_session( const char* map );

		// server entities; only valid inside a server call (GameFrame, an
		// input, a touch), while the server runs.
		sdk::CBasePlayer* player_entity( std::int32_t number ) const noexcept;

		// sent_eye_angles' question to act_for, and what answers it.
		struct sent_angles_t {
			EngineBridge* m_bridge;
			vector_t*     m_angles;
		};

		static bool ReadSentAngles( sdk::IVEngineClient& engine, void* context );

		// whether this process runs the server and its entities may be used.
		bool server_here( ) const noexcept;

		// the server's globals for reading entities; null when not server_here( ).
		const sdk::server_globals_t* readable_server( ) const noexcept;

		// whether an entity's fields can be found by name on this build.
		bool entity_fields_known( ) const noexcept;

		std::int32_t player_number( const void* entity ) const noexcept;
		float        seconds_taken( ) const noexcept;

		// the networked fields a coop guest reads from client entities, as
		// offsets into the entity; -1 where the client has none.
		// the count of the player's beams follows the handle of its own
		// (docs/re/map_triggers.md).
		struct tractor_beam_t {
			std::uint32_t m_handle;
			std::int32_t  m_count;
		};

		struct client_fields_t {
			const sdk::client_class_t*          m_base_animating{ };
			const sdk::client_class_t*          m_portal{ };
			sdk::entity_field_t< float >        m_seconds_taken;   // CPortal_Player m_StatsThisLevel.fNumSecondsTaken
			sdk::entity_field_t< std::int32_t > m_portals_placed;  // CPortal_Player m_StatsThisLevel.iNumPortalsPlaced
			sdk::entity_field_t< std::int32_t > m_team;            // CPortal_Player m_iTeamNum
			sdk::entity_field_t< std::uint8_t > m_skin;            // CBaseAnimating m_nSkin
			sdk::entity_field_t< std::int16_t > m_model_index;     // CBaseAnimating m_nModelIndex

			// CProp_Portal m_ptOrigin, its place in the world: m_vecOrigin is from a panel it stands on
			sdk::entity_field_t< vector_t >      m_portal_origin;
			sdk::entity_field_t< std::uint8_t >  m_portal_secondary;  // CProp_Portal m_bIsPortal2
			sdk::entity_field_t< std::uint8_t >  m_portal_activated;  // CProp_Portal m_bActivated
			sdk::entity_field_t< std::uint32_t > m_portal_fired_by;   // CProp_Portal m_hFiredByPlayer
			sdk::entity_field_t< vector_t >      m_local_origin;      // CPortal_Player portallocaldata.m_vecOrigin
			sdk::entity_field_t< vector_t >      m_other_origin;      // CPortal_Player portalnonlocaldata.m_vecOrigin
			sdk::entity_field_t< vector_t >      m_velocity;   // CPortal_Player m_vecVelocity[0], the local player's
			sdk::entity_field_t< std::uint32_t > m_flags;      // CPortal_Player m_fFlags
			sdk::entity_field_t< float >         m_eye_pitch;  // CPortal_Player m_angEyeAngles[0]
			sdk::entity_field_t< float >         m_eye_yaw;    // CPortal_Player m_angEyeAngles[1]
			sdk::entity_field_t< vector_t > m_view_offset;     // CPortal_Player m_vecViewOffset[0], the local player's

			// the portal gun the player holds (docs/re/crosshair.md)
			const sdk::client_class_t*           m_portalgun{ };     // CWeaponPortalgun
			sdk::entity_field_t< std::uint32_t > m_active_weapon;    // CPortal_Player m_hActiveWeapon
			sdk::entity_field_t< std::uint8_t >  m_can_fire_blue;    // CWeaponPortalgun m_bCanFirePortal1
			sdk::entity_field_t< std::uint8_t >  m_can_fire_orange;  // CWeaponPortalgun m_bCanFirePortal2
			sdk::entity_field_t< vector_t >      m_blue_portal;      // CWeaponPortalgun m_vecBluePortalPos
			sdk::entity_field_t< vector_t >      m_orange_portal;    // CWeaponPortalgun m_vecOrangePortalPos

			// whether every field that part reads was found.
			bool own_player_known( ) const noexcept;
			bool gun_known( ) const noexcept;
			bool portals_known( ) const noexcept;
			bool end_node_known( ) const noexcept;
		};

		// one of the local player's portals and where it was last seen.
		struct seen_portal_t {
			std::int32_t m_index{ -1 };
			vector_t     m_origin{ };
		};

		// coop_bridge.cpp
		void install_coop( );

		// false when a P2SR host couldn't reach this client.
		bool add_coop_commands( );

		// tells the server this client runs P2SR.
		void announce_coop( );
		bool hook_scoreboard( );

		// whether this side plays as role with a P2SR partner.
		bool linked( coop_role_t role ) const noexcept;
		void install_coop_level_timing( );
		void remove_coop_level_timing( );
		bool coop_level_timed( ) const noexcept;
		void coop_frame( bool playing );
		void coop_game_frame( );

		// coop_guest.cpp
		void find_client_fields( );
		void report_missing_fields( );
		void find_guest_sources( bool scoreboard );

		// whether a guest's own client can fire the event.
		bool guest_fires( event_t event ) const noexcept {
			return m_guest_source[ static_cast< std::size_t >( event ) ];
		}

		void set_guest_source( event_t event, bool fires ) noexcept {
			m_guest_source[ static_cast< std::size_t >( event ) ] = fires;
		}

		void guest_frame( );
		void guest_portals( const void* player, std::int32_t local, std::int32_t tick );
		void guest_flags( const void* player, std::int32_t tick );

		// takes the statistic's new count; true when the portals that are there
		// now are only to be noted, not reported.
		bool count_guest_portals( std::int32_t placed );

		// whether the portal stands elsewhere than when it was last seen.
		bool guest_portal_moved( std::int32_t index, const vector_t& origin );

		bool find_end_node( );
		void print_client_player( ) const;
		void install_client_buttons( );
		void remove_client_buttons( );

		// the players as the client sees them: the local one (slot's) with
		// its own buttons, the other at its networked position.
		void  client_players( std::int32_t slot, player_state_t& player, player_state_t& partner );
		void  on_scoreboard( std::int32_t portals, std::int32_t centiseconds );
		void* client_entity( std::int32_t index ) const noexcept;

		// the entity at index when it is of that class, else null.
		const void* entity_of_class( std::int32_t index, const sdk::client_class_t* wanted ) const;

		// runs act with the engine acting for a split-screen player (0, 1),
		// then for the one before again (bridge_views.cpp).
		bool         act_for( std::int32_t player, bool ( *act )( sdk::IVEngineClient& engine, void* context ),
		                      void*        context ) noexcept;
		std::int32_t end_node_model( ) const noexcept;
		void         reset_guest( ) noexcept;
		void         print_coop_status( print_fn_t print, void* context ) const;
		bool         set_user_setting( const char* name, const char* value );

		// p2sr_debug_events: 0 off, 1 every event but frame, 2 frame too.
		void set_debug_events( int level );

		// the values in the signature file, for the running OS.
		const game::engine_signatures_t* m_signatures{ };

		Events*       m_events{ };
		game_state_t* m_game_state{ };
		status_fn_t   m_status{ };
		void*         m_status_context{ };
		FrameMetrics* m_metrics{ };
		trace_fn_t    m_trace{ };
		void*         m_trace_context{ };

		std::thread                   m_watcher;
		std::atomic_bool              m_stop{ };
		std::atomic< bridge_state_t > m_state{ bridge_state_t::off };
		bool                          m_installed{ };
		bool                          m_game_thread_ready{ };
		bool                          m_hooks_removed{ };
		bool                          m_keep_config_out_of_cloud{ };

		// problems are fixed strings, written before the count is raised.
		const char*                m_problems[ max_problems ]{ };
		std::atomic< std::size_t > m_problem_count{ };

		portal2_modules_t       m_modules;
		Portal2Interfaces       m_interfaces;
		ConsoleCommandRegistry  m_commands;
		ConsoleCapture          m_console_capture;
		EngineModConsole        m_mod_console{ m_commands };
		WorldDraw               m_world_draw;
		bool                    m_debug_draw{ };  // p2sr_debug_draw
		development_gate_fn_t   m_development_gate{ };
		void*                   m_development_gate_context{ };
		variable_fn_t           m_variable_listener{ };
		void*                   m_variable_context{ };
		std::uint32_t           m_variable_thread{ };    // the game thread: the only one the listener hears
		bool                    m_variable_callback{ };  // VariableChanged is installed
		ScreenLines*            m_screen_lines{ };       // after m_commands: it removes its commands first
		SceneDepth              m_scene_depth;
		std::uint64_t           m_scene_frame{ ~std::uint64_t{} };  // the frame SceneFrame last projected
		std::uint8_t            m_scene_view{ };                    // the views SceneFrame projected in it
		std::uint8_t            m_logged_slots[ 2 ]{ 0xFF, 0xFF };  // split screen: each view's slot as last logged
		std::uint32_t           m_scene_views{ };                   // SceneDepth::views( ) at the last frame
		std::uint32_t           m_scene_quiet{ };                   // frames since a view reached it, up to 2
		sdk::IVEngineClient*    m_engine_client{ };
		SteamUser               m_steam_user;
		sdk::IMaterialSystem*   m_material_system{ };
		sdk::server_globals_t*  m_server_globals{ };
		sdk::client_globals_t** m_client_globals{ };
		con_var_t*              m_bonus_challenge{ };
		con_var_t*              m_timescale{ };   // host_timescale: hurry( )
		con_var_t*              m_cheats{ };      // sv_cheats: p2sr_debug_teleport needs it, as setpos does
		con_var_t*        m_player_avoidance{ };  // portal_use_player_avoidance: on, the robots pass through each other
		con_var_t*        m_cheats_flagged{ };    // sv_cheats_flagged: the session's cheat mark follows it
		ui_game_data_fn_t m_ui_game_data{ };      // CUIGameData::Get
		start_single_player_fn_t            m_start_single_player{ };  // CUIGameData::InitiateSinglePlayerPlay
		find_sound_fn_t                     m_find_sound{ };  // the engine's find-or-precache of a sound: its CSfxTable
		ChallengeStart                      m_challenge_start;  // a chamber that starts once the game is at its menu
		con_var_t*                          m_forward_speed{ };
		con_var_t*                          m_side_speed{ };
		sdk::CDemoRecorder*                 m_demo_recorder{ };
		DemoPlayer                          m_demo_player;
		KeyReleases                         m_key_releases;
		Aliases                             m_aliases;
		PlayerModel                         m_player_model;
		DemoRecorderData                    m_demo_recorder_data;
		sdk::IFileSystem*                   m_file_system{ };
		char                                m_demo_folder[ 260 ]{ };      // the search path start_recording added
		char                                m_run_save_folder[ 260 ]{ };  // the search path redirect_saves added
		SaveRedirect                        m_save_redirect;
		AssetMounts                         m_asset_mounts;  // the modpacks' VPKs, out before the file system goes
		sdk::entity_field_t< float >        m_seconds_taken;
		sdk::entity_field_t< std::uint8_t > m_sad_horn;

		VmtHook m_frame_stage_notify;
		VmtHook m_client_shutdown;
		VmtHook m_level_init_post_entity;
		VmtHook m_level_shutdown;
		VmtHook m_game_frame;
		VmtHook m_level_init;
		char    m_challenge_map[ 64 ]{ };  // challenge_at_level_init's map
		bool    m_challenge_at_init{ };    // and its value
		VmtHook m_start_recording;
		VmtHook m_stop_recording;
		VmtHook m_set_signon_state;
		VmtHook m_end_touch;
		Detour  m_accept_input;
		Detour  m_coop_start;
		Detour  m_portal_placement;
		Detour  m_process_usercmds;
		VmtHook m_dispatch_user_message;
		VmtHook m_crosshair_should_draw;

		// what the stock crosshair's ShouldDraw last answered, for each
		// split-screen slot (only the first outside it): -1 not yet, 0 or 1.
		std::atomic< std::int8_t > m_crosshair_drawn[ 2 ]{ -1, -1 };

		// split screen: each slot's view centre from the screen's and the
		// frame it was last on the screen in.
		struct view_centre_t {
			std::int32_t  m_x;
			std::int32_t  m_y;
			std::uint64_t m_frame;
		};

		view_centre_t m_view_centres[ 2 ]{ { 0, 0, ~std::uint64_t{} }, { 0, 0, ~std::uint64_t{} } };

		// which events have their hooks in; available( ) also needs the
		// server for the server-only ones, or on a coop guest the guest's
		// own source for them.
		bool m_hooked[ event_count ]{ };
		bool m_guest_source[ event_count ]{ };

		// frame and level state.
		LevelTracker   m_level;
		CmTimerTracker m_cm_timer;
		RunStartHold   m_run_start;
		float          m_unhurried_speed{ 1.0f };  // the game's speed before hurry( true )
		bool           m_hurries{ };

		// instant savestates, and the trackers as each one saw them.
		struct savestate_trackers_t {
			LevelTracker   m_level;
			CmTimerTracker m_cm_timer;
			RunStartHold   m_run_start;
		};

		SavestateService                      m_savestates;
		HeldInput                             m_held_input;     // what a load keeps held
		OnlineGuest                           m_online_guest;   // its connection over a savestate
		std::chrono::steady_clock::time_point m_guest_wait{ };  // when a savestate began to wait for it; none: 0
		savestate_trackers_t                  m_savestate_trackers[ savestates::slot_limit ]{ };
		std::uint64_t                         m_frame{ };
		std::chrono::steady_clock::time_point m_last_frame{ };
		bool                                  m_server_active{ };  // GameFrame ran since the level loaded
		bool             m_server_seen{ };  // GameFrame ran since the client connected: the role is host
		coop_role_t      m_role{ coop_role_t::none };
		player_state_t   m_server_players[ 2 ]{ };
		bool             m_alive[ 2 ]{ };
		CrouchFlyTracker m_crouch_fly[ 2 ]{ };
		sdk::entity_field_t< tractor_beam_t >
		    m_tractor_beam;  // the player's m_PortalLocal.m_hTractorBeam; unknown until looked for
		sdk::entity_field_t< vector_t > m_view_offset;  // the player's m_vecViewOffset; unknown until looked for
		bool                            m_view_offset_looked{ };  // looked for once, with the first player asked about
		using set_vector_fn_t = void( P2SR_THISCALL* )( void* self, const vector_t& value );
		set_vector_fn_t m_set_abs_origin{ };    // CBaseEntity::SetAbsOrigin; null when not found
		set_vector_fn_t m_set_abs_velocity{ };  // CBaseEntity::SetAbsVelocity; null when not found
		using global_index_fn_t   = std::int32_t( P2SR_CDECL* )( const char* name );
		using global_counter_fn_t = void( P2SR_CDECL* )( std::int32_t index, std::int32_t counter );
		global_index_fn_t   m_global_index{ };    // GlobalEntity_GetIndex; null when not found
		global_counter_fn_t m_global_counter{ };  // GlobalEntity_SetCounter; null when not found

		// server_entity's portal and portal gun fields, looked for in
		// the first one's data map.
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

		// what portal_fields reads of each class. weapon_of: -1 without a weapon.
		std::int32_t weapon_of( sdk::CBasePlayer* player ) const noexcept;
		void         read_portal( sdk::CBaseEntity* entity, server_entity_t& found ) const noexcept;
		void         read_portal_gun( sdk::CBaseEntity* entity, server_entity_t& found ) const noexcept;

		void                         portal_fields( sdk::CBaseEntity* entity, server_entity_t& found ) const noexcept;
		mutable portal_fields_t      m_portal_fields;
		mutable gun_fields_t         m_gun_fields;
		mutable entity_field_cache_t m_entity_fields;  // server_entity_field's

		// what paint_at says where there is no gel; the gels are numbered below it.
		static constexpr std::int32_t no_gel{ 4 };

		// the gel with the most texels in m_paint_colors, as the player's
		// movement picks it; no_gel without one.
		std::int32_t most_painted( ) const noexcept;

		// paint_at's texels: the engine grows it, and it is kept so a query
		// allocates only when an area has more texels than any before.
		mutable utl_vector_t< std::uint8_t > m_paint_colors{ };
		bool                                 m_flags_touched[ 2 ]{ };
		std::uint32_t m_buttons_seen[ 2 ]{ };  // every command's buttons since the last snapshot, per player
		struct command_source_t {
			command_source_fn_t m_source;
			void*               m_context;
		};

		command_source_t m_command_sources[ 2 ]{ };  // set_command_source's, per player
		struct debug_drive_t {
			std::int32_t m_player{ -1 };
			std::int32_t m_first_tick{ -1 };
			std::int32_t m_ticks{ };
		};

		debug_drive_t m_debug_drive{ };  // p2sr_debug_drive's walk
		char          m_demo_name[ 260 ]{ };
		bool          m_demo_waiting{ };  // recording, but its first tick isn't recorded yet
		bool          m_playing_demo{ };  // last frame's IsPlayingDemo
		int           m_debug_events{ };
		bool          m_pause_trace{ };  // p2sr_debug_pause_trace: one line per frame

		// coop (coop_bridge.cpp).
		CoopPartnerTracker                    m_coop;
		std::chrono::steady_clock::time_point m_coop_epoch{ };
		coop_sync_fn_t                        m_coop_sync_listener{ };
		void*                                 m_coop_sync_context{ };
		coop_sync_fn_t                        m_coop_ask_listener{ };
		void*                                 m_coop_ask_context{ };
		sdk::IVEngineServer*                  m_engine_server{ };
		sdk::IClientEntityList*               m_entity_list{ };
		sdk::IVModelInfoClient*               m_model_info{ };
		client_fields_t                       m_client_fields;
		std::uint32_t                         m_host_poll{ };  // server ticks until the guest's setting is read again
		bool                                  m_guest_primed{ };   // the guest's portal count was read this level
		std::int32_t                          m_guest_portals{ };  // the local player's portals placed, last seen
		std::int32_t  m_guest_pending_portals{ };                  // placements whose portal wasn't seen moving yet
		std::uint32_t m_guest_pending_frames{ };
		seen_portal_t m_seen_portals[ 4 ]{ };
		std::int32_t  m_end_node_index{ -1 };
		const void*   m_end_node{ };
		std::uint32_t m_end_node_search{ };        // frames until the next search
		std::int32_t  m_scoreboard_portals{ -1 };  // the last ScoreboardTempUpdate
		std::int32_t  m_scoreboard_centiseconds{ -1 };

		// coop level timing (coop_bridge.cpp).
		CoopLevelTracker m_coop_level;
		CommandWrap      m_transition_video;    // playvideo_end_level_transition
		CommandWrap      m_transition_fadeout;  // stop_transition_videos_fadeout
		CommandWrap      m_intro_video;         // playvideo_exitcommand_nointerrupt
		const con_var_t* m_primary_fullscreen{ };
		con_var_t*       m_force_user{ };       // in_forceuser: the splitscreen player the keyboard and mouse play
		bool             m_change_callback{ };  // ConVarChanged is installed

		// name2, the second splitscreen player's name, and what it had
		// before name_second_player renamed it.
		con_var_t*  m_second_name{ };
		std::string m_second_name_saved;
		int         m_second_name_flags{ };
		bool        m_second_named{ };

		// a guest's own players (coop_guest.cpp): its buttons from
		// the client's button commands, wrapped ('+' then '-' per button),
		// and, for the game test, a splitscreen slot read the guest's way.
		ClientButtons m_client_buttons;
		CommandWrap   m_button_wraps[ client_button_count * 2 ];
		bool          m_buttons_wrapped{ };
		std::int32_t  m_client_view_slot{ -1 };  // p2sr_debug_client_player; -1 off
	};

}

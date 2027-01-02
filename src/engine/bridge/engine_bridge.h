#pragma once

#include "aliases.h"
#include "assets/asset_mounts.h"
#include "bridge_logic.h"
#include "bridge_types.h"
#include "callback.h"
#include "captions.h"
#include "client/client_dll.h"
#include "command_watch.h"
#include "console_capture.h"
#include "console_commands.h"
#include "coop_guest.h"
#include "coop_logic.h"
#include "debug_commands.h"
#include "demo_player.h"
#include "demo_recorder_data.h"
#include "engine/engine_server.h"
#include "engine/models.h"
#include "engine/net_channel.h"
#include "entity_field.h"
#include "events.h"
#include "finished_courses.h"
#include "frame_metrics.h"
#include "game_config.h"
#include "game_state.h"
#include "gameplay_watch.h"
#include "held_input.h"
#include "key_releases.h"
#include "menu_start.h"
#include "mod_console.h"
#include "online_guest.h"
#include "player_fade.h"
#include "portal2_context.h"
#include "robot.h"
#include "rush.h"
#include "save_redirect.h"
#include "savestate_service.h"
#include "script_compiler.h"
#include "search_paths.h"
#include "server/entities.h"
#include "server/global_vars.h"
#include "server/server_dll.h"
#include "server/user_command.h"
#include "server/variant.h"
#include "start_hold.h"
#include "steam_user.h"
#include "typed_hook.h"
#include "unsaved_marks.h"
#include "world/map_entities.h"
#include "world/player_model.h"
#include "world/scene_depth.h"
#include "world/world_draw.h"
#include "world/world_view.h"

#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <string>
#include <thread>
#include <vector>

namespace p2sr {
	namespace sdk {
		class CChallengeModeEndNode;
		class CDemoRecorder;
		class CHUDQuickInfo;
		class CPortalMPGameRules;
	}

	// the engine bridge: fires every event in core/events.h at the engine moment it describes,
	// refreshes the game_state_t snapshot once per frame, and registers p2sr_status and the debug
	// commands. everything here is for the game thread, but install( ), state( ) and problem( ).
	class EngineBridge {
	public:
		static constexpr std::size_t max_problems{ 16 };

		~EngineBridge( );
		EngineBridge( )                                = default;
		EngineBridge( const EngineBridge& )            = delete;
		EngineBridge& operator=( const EngineBridge& ) = delete;

		// events and state belong to the client and outlive the bridge.
		// status prints p2sr_status; it is called on the game thread.
		bool install( Events& events, game_state_t& state, status_fn_t status, void* status_context );

		// what `record` does, but to a path outside the game folder too, which `record` refuses. path has no extension.
		// false when a demo records or plays already or the client refuses (its reason goes to the console).
		bool start_recording( const char* path );

		// a folder the engine may write to: the file system only writes under a search path. added at the tail under
		// the "P2SR_DEMOS" id, so the game's own files are always found first; removed with the hooks.
		bool allow_writes_to( const char* folder );

		// from now on the game's own save and load keep the client's run saves (save_redirect.h) in
		// run_saves, which becomes a search path of its own. from the first frame event on. false,
		// with the reason in p2sr_status, when the file system isn't found or can't be hooked.
		bool redirect_saves( const char* run_saves );

		// the client's folders among the game's search paths, and everywhere the game looks now (SearchPaths::mounted).
		SearchPaths& search_paths( );
		bool         mounted_content( mounted_content_t& content ) const;

		// modpacks (docs/re/modpacks.md): the file system's VPK list and the material
		// system's reloads. null before the first frame event, or when either wasn't found.
		AssetMounts* asset_mounts( );

		// stops the current recording, whoever started it; nothing when none runs.
		void stop_recording( );

		// whether a recording runs, whoever started it. one that still waits for its file may not get it: the game
		// state shows it only when the last one did.
		bool recording( ) const noexcept;

		// instant savestates (savestate_service.h): a save or load of slot (0 to savestates::slot_limit - 1) at the
		// start of a later frame; done runs once it did, on the game thread. the bridge's own level and challenge
		// mode timer tracking come back with a load. false when one is waiting already or they aren't available.
		bool request_savestate( savestate_op_t op, std::size_t slot, savestate_done_fn_t done, void* context );

		// the one that waits doesn't run; whoever asked hears why.
		void drop_savestate( const char* why );

		// an instant restart (features/run/instant_restart.h): the load of a savestate made while a level's start was
		// held. the running level ends first, as its shutdown would end it, and the loaded start is held until let go.
		bool request_restart( std::size_t slot, savestate_done_fn_t done, void* context );

		// keeps the loaded level's start back: game_state_t says the level still loads. a save asked for meanwhile runs
		// at its hold_until's server tick, up to which the game runs faster.
		StartHold& start_hold( ) noexcept;

		// slot holds a savestate of the map that runs.
		bool savestate_saved( std::size_t slot ) const noexcept;

		bool        instant_savestates( ) const noexcept;
		const char* instant_savestates_problem( ) const noexcept;

		// a console command line, run at the engine's own point in the frame as if
		// typed into the console. false before the engine is up.
		bool run_command( const char* command );

		// plays a sound file under sound/ ("ui/menu_focus.wav") the way the stock menus do: on the
		// local player, through the engine's sound system and its master volume, never into a demo
		// (the menus' sounds). volume 0 to 1. false before the engine's sound interface is reached.
		bool play_ui_sound( const char* file, float volume );

		// the engine's sound interface was found.
		bool ui_sound_available( ) const noexcept {
			return m_interfaces.engine_sound( ) != nullptr;
		}

		// the menus' sounds play while the game is paused; without it, one asked for then plays once it resumes.
		bool ui_sound_plays_paused( ) const noexcept {
			return m_marks_ui_sounds;
		}

		// lets go of the player's held key buttons (held_buttons.h; "-moveleft" with no key
		// number, whichever keys hold it): after a demo stops, and when Solo Co-op's Switch
		// robot key hands the controls over. the number of buttons let go of.
		std::size_t release_buttons( );

		// a console command of a feature, gone with the bridge's own at the game's shutdown. completion gives the lines
		// both consoles offer after its name (CompletionLines); flags are FCVAR_*. game thread, from the first
		// frame event on; false before that or when the console is out of reach.
		bool add_command( const char* name, const char* help, ConsoleCommandRegistry::callback_fn_t callback,
		                  ConsoleCommandRegistry::completion_fn_t completion = nullptr, int flags = 0 );

		// one that is followed by one of words, "next|prev|zone [name]": its help, a sentence without its period, ends
		// in them, and both consoles complete them.
		bool add_word_command( const char* name, const char* help, const char* words,
		                       ConsoleCommandRegistry::callback_fn_t callback );

		// a command's name from before it was renamed: it still runs, and the consoles don't list it.
		bool add_old_command( const char* name, const char* help, ConsoleCommandRegistry::callback_fn_t callback );

		// an engine console variable to read; null when there is none. game thread, from the first frame event on.
		const sdk::ConVar* find_variable( const char* name ) const;

		// the game's detail levels (Shader detail and the others), which it applies again after every level start, leave
		// the variable alone from now on (docs/re/display_adjustments.md). false when there is none of that name.
		bool keep_from_detail_levels( const char* name );

		// one listener for every console variable set on the game thread from now on (the run badge's rules), through
		// the console's global change callback; null stops. game thread, from the first frame event on.
		using variable_fn_t = void ( * )( void* context, const sdk::ConVar* variable );
		void set_variable_listener( variable_fn_t listener, void* context );

		// the p2sr_debug_* commands: what they ask before they act, and what they left on.
		DebugCommands& debug( ) noexcept;

		// puts the engine's sv_cheats_flagged back to 0, which only sv_cheats going on sets (and connect and
		// disconnect clear): while it is 1 the match session's cheat mark comes back every frame (docs/re/coop.md).
		// call it only where this game runs the server with sv_cheats off. true when it reads 0 afterwards.
		bool clear_cheats_flagged( );

		// the engine's console (VEngineCvar007), for a CommandWrap; null before the bridge reached it.
		sdk::ICvar* cvar( ) const noexcept;

		// the game console's output from the first frame on, without what the filter hides. null when the capture couldn't
		// install (p2sr_status says why). any thread may read it. the filter may be set before the first frame.
		ConsoleLog* console_log( ) noexcept;
		void        set_console_filter( std::vector< console_rule_t > rules );

		// every console command and variable, for the console's completion; false before the console is reached or when
		// the command list isn't known on this OS. when the console opens, never per frame.
		bool visit_console_commands( console_command_visit_fn_t visit, void* context ) const;

		// the game's own completion of a command's arguments; game thread only, when the typed line changes.
		bool visit_command_arguments( const char* line, console_argument_visit_fn_t visit, void* context ) const;

		// a console variable's value as text; null for a command, an unknown name, or before the console is reached.
		const char* console_variable( const char* name ) const;

		// whether a module other than the core is a Source server plugin (SAR, say). for map loads, never per frame.
		bool server_plugins_loaded( ) const;

		// whether the module at base is a Source server plugin: one that isn't the core and answers CreateInterface for
		// ISERVERPLUGINCALLBACKS. it reads the module's exports, never the disk.
		static bool server_plugin( std::uintptr_t base ) noexcept;

		// whether the developer console is open (IVEngineClient::Con_IsVisible); false before the engine is there.
		bool console_visible( ) const noexcept;

		// the 64-bit Steam ID the game runs as: the signed-in account from the Steam API (steam_account_id( )), else
		// the local player's account in player_info_t once a map is loaded; 0 when neither can be read.
		std::uint64_t local_steam_id( ) const noexcept;

		// the signed-in account from the Steam API alone (docs/re/steam_user.md): known
		// from the first frames at the main menu once the game initialised Steam; 0
		// before, without the Steam API's exports, or after the hooks are out.
		std::uint64_t steam_account_id( ) const noexcept;

		// plays a demo from anywhere, the user data folder included; from a map, the game leaves that first. false when
		// it can't, and demo_problem( ) says why.
		bool play_demo( const char* path );

		// why the last play_demo( ) played nothing, for the player; null when it played.
		const char* demo_problem( ) const noexcept;

		// the recorder's custom data and a demo's variables (DemoRecorderData). nothing while the recorder isn't hooked.
		bool demo_takes_data( ) const;
		bool write_demo_data( const void* data, std::size_t size );
		bool visit_demo_variables( DemoRecorderData::variable_fn_t visit, void* context ) const;
		void set_demo_variable_listener( DemoRecorderData::variable_fn_t listener, void* context );

		// told of every demo file the engine opens for data and closes; kept from before the recorder is hooked.
		void set_demo_file_listener( const DemoRecorderData::file_listener_t& listener ) noexcept;

		// the ghost's player model (player_model.h), as the player in control looks;
		// with no pose it goes. false when it can't be drawn (p2sr_status says why).
		bool show_ghost_model( const player_pose_t* pose );

		// what p2sr_status adds about that model; empty when there is nothing to say.
		const char* ghost_model_note( ) const noexcept {
			return m_player_model.note( );
		}

		// fades a player's (0 blue, 1 orange) model and gun out on this client alone, or back in, until the level ends
		// (player_fade.h). false for another player, outside a level, or when it isn't known how (p2sr_status says why).
		bool set_player_fade( std::int32_t player, bool shown ) noexcept;

		// null before the engine is there, after the hooks are out, or when this OS has none (p2sr_status says why).
		DemoPlayer* demo_player( ) noexcept;

		// why the client rushes the game now, and the mute of the engine's mixer.
		Rush& rush( ) noexcept;

		// how many ticks the server was called for without simulating one: it was paused.
		std::uint32_t idle_ticks( ) const noexcept;

		// how many demos played to their own end (DemoPlayer::ends).
		std::uint32_t demo_ends( ) noexcept;

		// the command bound to an engine key code (ButtonCode_t): the engine's own string, valid until the bind
		// changes. null for no bind, a code out of range, or before the engine is there.
		const char* key_binding( std::int32_t code ) const noexcept;

		// what a console alias runs, the engine's own string. null without it, or without the alias list (p2sr_status).
		const char* alias_value( std::string_view name ) const noexcept;

		// the keys that went up since the last frame.
		KeyReleases& key_releases( ) noexcept;

		Captions&       captions( ) noexcept;
		ScriptCompiler& script_compiler( ) noexcept;
		GameplayWatch&  gameplay( ) noexcept;
		CommandWatch&   command_watch( ) noexcept;

		// the game's own config, and the settings in it.
		GameConfig& game_config( ) noexcept;

		// the cvars a savestate's load leaves as they are besides the archived ones (GameConfig::keep).
		void set_kept_variables( std::vector< const char* > names );

		// adds name2 while the second player goes by another name.
		void add_held_name( player_cvars_t& held ) const;

		// the material system's current video mode: the size, whether the game runs windowed, and whether that window
		// has no border. false when it isn't known. never per frame.
		bool video_mode( std::int32_t& width, std::int32_t& height, bool& windowed, bool& borderless ) const noexcept;

		// the engine's world-to-screen matrix and the screen size in pixels; false before the engine is there.
		bool view( view_matrix_t& matrix, float& width, float& height ) const noexcept;

		// shapes drawn in the world every frame until cleared (world_draw.h); they reach the screen through lines,
		// which the UI draws. set it before install( ); null draws nothing.
		WorldDraw& world_draw( ) noexcept;

		void set_screen_lines( ScreenLines* lines ) noexcept;

		// the UI's drawer for the world overlay against the scene's depth (scene_depth.h), called on the render thread.
		// set it before install( ); without it the overlay is drawn whole.
		void set_scene_draw( SceneDepth::draw_fn_t draw, void* context ) noexcept;

		// what a faded player's model is drawn over; before install( ) too.
		void set_scene_backdrop( ModelBackdrop* backdrop ) noexcept;

		// a game test run (-p2sr_test): the game never copies a config
		// it writes into the player's Steam Cloud. set it before install( ).
		void keep_config_out_of_cloud( ) noexcept;

		// the mod API's console (mods/mod_loader.h): mod commands and cvars, once the bridge reached the console.
		mods::ModConsole& mod_console( ) noexcept;

		// moves a player on the server: 0 is the local player (blue), 1 the partner. null
		// arguments keep that part. false for a coop guest, no such player or an unknown
		// slot. gameplay: only for practice_only features, which check the mode themselves.
		bool teleport( std::int32_t player, const vector_t* position, const vector_t* angles,
		               const vector_t* velocity );

		// a player put at a position with a velocity, which keeps its interpolation: a placement every tick draws
		// smoothly, where teleport stands it still for two ticks. false as teleport.
		bool place_player( std::int32_t player, const vector_t& position, const vector_t& velocity );

		// whether the game holds a player (0 blue, 1 orange) of the server: frozen, or looking through a camera of the map
		// (docs/re/coop_campaign.md, "What holds a player"). a movie holds nobody. false for a coop guest or no such player.
		bool player_held( std::int32_t player ) const noexcept;

		// sets the counter of one of the server's global states, which a changelevel keeps (the coop dialogue flags).
		// false for a coop guest or when the state doesn't exist.
		bool set_server_global( const char* name, std::int32_t counter );

		// how the level that runs began: "new_level", "save" (such as the one a death loads), "transition" or "unknown",
		// when the server can't be read. a fresh level is a new one. level_from_save is also true when nobody knows.
		const char* level_began( ) const noexcept;
		bool        level_from_save( ) const noexcept;
		bool        fresh_level( ) const noexcept;

		// one of the server's entities by its index (its edict), with what its data maps say of its portal, portal gun
		// or weapon. false for none, or for a coop guest.
		bool server_entity( std::int32_t index, server_entity_t& entity ) const noexcept;

		// whether the server has an entity of this class. it reads every one: once per level, never per frame. false
		// for a coop guest.
		bool server_has( const char* class_name ) const noexcept;

		// a server entity's field by its name in the data map (docs/re/entity_fields.md), dotted for one
		// inside a structure: a float is rounded, a handle is its entity's index or -1. false for no such
		// entity or field, another type, or a coop guest. each field is looked up once and kept.
		bool server_entity_field( std::int32_t index, const char* field, std::int64_t& value ) const noexcept;

		// what is on one of the server's floor buttons that a robot can press (docs/re/coop_presses.md). false for any
		// other entity, or for a coop guest.
		bool floor_button( std::int32_t index, floor_button_t& button );

		// a player (0 blue, 1 orange) presses that button and lets go of it, both in the server's next tick. false when
		// one of the two inputs didn't get there. gameplay: only for practice_only features.
		bool tap_floor_button( std::int32_t index, std::int32_t player );

		// the gel on the world's surface straight under place, within a hull's height
		// (docs/re/paint.md): the engine's paint power with the most texels there (0 bounce, 2
		// speed, 3 portal), 4 for bare. false when it isn't known or for a coop guest.
		bool paint_at( const vector_t& place, std::int32_t& power ) const noexcept;

		// the box mins to maxs moved through the server's world, against what stops a player
		// (docs/re/traces.md). only and count list the entities it meets, skip the one it
		// doesn't (SweepFilter). false, out untouched, when it isn't known or for a coop guest.
		bool sweep( const vector_t& from, const vector_t& to, const vector_t& mins, const vector_t& maxs,
		            const std::int32_t* only, std::size_t count, std::int32_t skip, sweep_t& out ) const noexcept;
		// the same against everything but the count entities listed in past.
		bool sweep_past( const vector_t& from, const vector_t& to, const vector_t& mins, const vector_t& maxs,
		                 const std::int32_t* past, std::size_t count, sweep_t& out ) const noexcept;

		// whether the game's movement lets one robot block the other
		// (docs/re/traces.md); true when the variable that says so isn't there.
		bool players_collide( ) const noexcept;

		// moves one of the server's entities as ent_teleport does, a physics object
		// too. arguments, answer and rule as teleport.
		bool move_entity( std::int32_t index, const vector_t* position, const vector_t* angles,
		                  const vector_t* velocity );

		// a feature's inputs for one player (0 the local player, 1 the partner) in place of the ones its
		// client sends (docs/re/input_hud.md); a null source gives the player its own back. false, nothing
		// set, for another player or without the server's hook. only for practice_only features.
		bool set_command_source( std::int32_t player, command_source_fn_t source, void* context ) noexcept;

		// a player's (0, 1) view angles on this client, as its next command takes them and its view
		// shows them: either split-screen player, or the one player outside split screen. false
		// otherwise. it changes what the client sends: only for practice or test features.
		bool set_view_angles( std::int32_t player, const vector_t& angles ) noexcept;

		// what this client has for a player's (0, 1) view: its own view angles, the same players as set_view_angles;
		// and the eye angles the server sent for its entity. false when not known.
		bool client_view( std::int32_t player, vector_t& angles ) noexcept;
		bool sent_eye_angles( std::int32_t player, vector_t& angles ) noexcept;

		// the eye and the view (pitch, yaw) this client last drew a player's (0, 1) view from: what the screen shows,
		// smoothing included. the same players as set_view_angles.
		bool drawn_view( std::int32_t player, vector_t& eye, vector_t& angles ) const noexcept;

		// the view offset (the eye less the origin) of the player the game state shows as m_player (docs/re/view_offset.md),
		// from the server or, for a coop guest or a demo, the client. false when not known. read only when asked.
		bool player_view_offset( vector_t& offset ) noexcept;

		// the ticks the challenge mode timer has counted this attempt, as of
		// the last server tick; -1 when it isn't running or isn't known.
		std::int32_t cm_timer_ticks( ) const noexcept {
			return m_cm_timer.ticks( );
		}

		// a level's run starts no earlier than this server tick from now on: later than any for until it is known, -1
		// for when the game says. nothing where the game's start isn't found.
		void         set_run_start( std::int32_t tick ) noexcept;
		std::int32_t run_start( ) const noexcept;

		// and it hasn't started yet, so there is no timer either.
		bool run_start_waits( ) const noexcept;

		// what a split-screen level's start marks as finished never reaches the player's saved coop progress.
		bool marks_unsaved( ) const noexcept;

		// Solo Co-op's hub has only courses 1 to count (0 to 4) finished from its next start on, in the running game alone;
		// FinishedCourses::off ends that. a match session keeps or puts back the game's own. false: it stays off.
		bool         set_finished_courses( std::int32_t count );
		std::int32_t finished_courses( ) const noexcept;

		// one player (0 blue, 1 orange) as the server had it at its last tick, whichever of them the keyboard plays.
		// m_known is false when that player isn't there or for a coop guest.
		player_state_t server_player( std::int32_t player ) const noexcept;

		// the server's entities that have a collision box or outputs (map_entities.h). it walks every entity: once per
		// level, never per frame. false, with the reason, for a coop guest, in the menu or when the fields aren't known.
		bool map_entities( map_entities_t& entities, const char*& reason ) const;

		// what may hurt a robot of the server: its m_takedamage, sdk::DAMAGE_NO for nothing (docs/re/map_triggers.md, "Chapter
		// setups"). a spawn sets it afresh. false when the server doesn't run here or the field isn't found.
		bool set_player_damage( std::int32_t player, std::uint8_t mode );

		// a player in the air counts as one who jumped until they land; their crouch is over at once; or the way into it takes
		// that many milliseconds more (docs/re/demo_playback.md). false when it isn't known or for a coop guest.
		bool set_player_jumped( std::int32_t player );
		bool end_player_crouch( std::int32_t player );
		bool set_player_crouch_time( std::int32_t player, std::int32_t left );

		// a chapter run's setups on the server's local player, as srconfigs gives them through SAR (docs/re/map_triggers.md,
		// "Chapter setups"): betsrighter takes no damage, the crouch fly next to no gravity. false, with why, if it can't.
		bool give_chapter_setup( bool betsrighter, bool fly, const char*& why );

		// starts a challenge mode run of the chamber as the game's own menu does (docs/re/engine_events.md), in a map a few
		// frames later, at the menu. false when that path wasn't found or map is empty.
		bool start_challenge_mode( const char* map );

		// every level init of map sets sv_bonus_challenge first, for a coop map's end flags; nullptr ends that.
		void challenge_at_level_init( const char* map, bool challenge ) noexcept;

		// the workshop map about to load is for two (docs/re/coop.md, "Coop workshop maps").
		void set_community_coop( bool coop ) noexcept;

		// start_challenge_mode can run.
		bool can_start_challenge_mode( ) const noexcept {
			return m_starts_single_player && !m_hooks_removed;
		}

		// the robot the player controls in coop (docs/re/coop.md); none otherwise.
		robot_t robot( ) const noexcept;

		// the splitscreen player the keyboard and mouse play: 0 or 1.
		std::int32_t controlled_slot( ) const noexcept;

		// Solo Co-op's second splitscreen player (orange) on the coop scoreboard (docs/re/coop.md,
		// "The second player's name"); null gives name2 back the value it had. while it is renamed,
		// name2 isn't saved to the game's config. false when the name has nothing printable.
		bool name_second_player( const char* name );

		coop_partner_t coop_partner( ) const noexcept;

		// the portal gun the local player holds, or in split screen slot's robot (0 blue, 1 orange).
		// false, out cleared, outside a map or when the fields weren't found.
		bool portal_gun( std::int32_t slot, portal_gun_t& out ) const noexcept;

		// whether the game draws its own crosshair (docs/re/crosshair.md): what the game's
		// own call answered when slot's HUD last asked; outside split screen there is one,
		// whatever the slot. false, shown untouched, while it isn't known.
		bool crosshair_drawn( std::int32_t slot, bool& shown ) const noexcept;

		// split screen: whether slot's view (0, 1) was on the screen in the last
		// frame, and its centre in pixels from the whole screen's. false outside split
		// screen, for a view the other one covers, and while the views aren't reached.
		bool split_view_centre( std::int32_t slot, std::int32_t& x, std::int32_t& y ) const noexcept;

		std::int32_t coop_partner_protocol( ) const noexcept;

		// the connection to the coop partner (read_coop_connection): a few virtual
		// calls on the engine's own net channel, nothing sent. none outside coop.
		coop_connection_t coop_connection( ) const;

		// whether the game shows its own red connection warning at the top right: nothing arrived from the server for
		// 4 seconds (docs/re/coop.md, "Connection warning"). two virtual calls, for an online coop session.
		bool connection_warning( ) const;

		// the host's half of the channel: one line its guest runs as "p2sr_coop_sync <line>". false unless this hosts a
		// P2SR guest and the line is coop_line_safe. a handful per attempt, never per frame.
		bool send_coop_sync( const char* line );

		// the guest's half: every sync line from a P2SR host, its arguments after the command name. null stops.
		void set_coop_sync_listener( coop_sync_fn_t listener, void* context ) noexcept {
			m_coop_sync_listener = listener;
			m_coop_sync_context  = context;
		}

		// the guest's half of the request channel: one line for its P2SR host's
		// p2sr_coop_ask, sent as "cmd p2sr_coop_ask <line>". false unless this is a
		// guest of a host known to run P2SR and the line is coop_line_safe.
		bool send_coop_ask( const char* line );

		// the host's half: every request line its guest sent, its arguments after the
		// command name; the host's own console reaches it too. null stops.
		void set_coop_ask_listener( coop_sync_fn_t listener, void* context ) noexcept {
			m_coop_ask_listener = listener;
			m_coop_ask_context  = context;
		}

		// the guest's half: its host loaded a savestate, so the game's timer goes back with no new attempt.
		void expect_host_load( ) noexcept {
			m_cm_timer.expect_load( );
		}

		// a userinfo setting of this player for its P2SR partner; the value must be coop_line_safe. false without such
		// a partner. a handful per session (docs/re/coop.md, rule 7).
		bool set_coop_setting( const char* name, const char* value );

		// the host's read of its P2SR guest's setting; "" for any other partner, and for a name this client hasn't set
		// itself (the engine would print a developer line).
		const char* coop_partner_setting( const char* name ) const;

		// removes every hook and command; safe to call twice. the game's own
		// shutdown already does this while its modules are still loaded.
		void remove( );

		// what it is doing now, for the demos.
		void report( Report& report ) const;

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

		// the bridge's p2sr_status lines: its state, the events it can't fire, and its problems.
		void print_status( print_fn_t print, void* context ) const;

		// p2sr_trace 0|1 calls trace; metrics gets every rendered frame with its input reads and render stages. both
		// outlive the bridge. call before install( ); null leaves p2sr_trace out.
		void set_frame_trace( FrameMetrics* metrics, trace_fn_t trace, void* context ) noexcept;

		// who is told, on the game thread, that a frame's drawing is recorded; null for nobody.
		void set_frame_recorded( void ( *recorded )( ) ) noexcept;

	private:
		// the development commands look at everything here.
		friend class DebugCommands;

		// the game tick the running recording's first tick is.
		std::int32_t recording_first_tick( ) const noexcept;

		static EngineBridge* m_instance;

		// the client's.
		static void FrameStageNotify( sdk::IBaseClientDLL* client, int stage );
		static void Shutdown( sdk::IBaseClientDLL* client );
		static void LevelInitPostEntity( sdk::IBaseClientDLL* client );
		static void LevelShutdown( sdk::IBaseClientDLL* client );
		static bool DispatchUserMessage( sdk::IBaseClientDLL* client, int type, void* data );
		static bool ShouldDraw( sdk::CHUDQuickInfo* panel );

		static inline Hook< void( sdk::IBaseClientDLL*, int stage ) >            m_FrameStageNotify;
		static inline Hook< void( sdk::IBaseClientDLL* ) >                       m_Shutdown;
		static inline Hook< void( sdk::IBaseClientDLL* ) >                       m_LevelInitPostEntity;
		static inline Hook< void( sdk::IBaseClientDLL* ) >                       m_LevelShutdown;
		static inline Hook< bool( sdk::IBaseClientDLL*, int type, void* data ) > m_DispatchUserMessage;
		static inline Hook< bool( sdk::CHUDQuickInfo* ) >                        m_ShouldDraw;

		// the server's.
		static void GameFrame( sdk::IServerGameDLL* server, bool simulating );
		static bool LevelInit( sdk::IServerGameDLL* server, const char* map, const char* entities,
		                       const char* old_level, const char* landmark, bool load_game, bool background );
		static bool AcceptInput( sdk::CBaseEntity* entity, const char* input, sdk::CBaseEntity* activator,
		                         sdk::CBaseEntity* caller, sdk::variant_t value, int output );
		static void ProcessUsercmds( sdk::CBasePlayer* player, sdk::CUserCmd* commands, int count, int total,
		                             int dropped, bool paused );
		static void PlaceAfterShot( sdk::CProp_Portal* portal );
		static void StartRun( sdk::CPortalMPGameRules* rules );
		void        start_run( sdk::CPortalMPGameRules* rules );
		void        put_back_courses( );
		static void Touch( sdk::CChallengeModeEndNode* node, sdk::CBaseEntity* other );

		static inline Hook< void( sdk::IServerGameDLL*, bool simulating ) > m_GameFrame;

		static inline Hook< bool( sdk::IServerGameDLL*, const char* map, const char* entities, const char* old_level, const char* landmark, bool load_game, bool background ) > m_LevelInit;
		static inline Hook< bool( sdk::CBaseEntity*, const char* input, sdk::CBaseEntity* activator, sdk::CBaseEntity* caller, sdk::variant_t value, int output ) >             m_AcceptInput;
		static inline Hook< void( sdk::CBasePlayer*, sdk::CUserCmd* commands, int count, int total, int dropped, bool paused ) >                                                m_ProcessUsercmds;

		static inline Hook< void( sdk::CProp_Portal* ) >                                   m_PlaceAfterShot;
		static inline Hook< void( sdk::CPortalMPGameRules* ) >                             m_StartRun;
		static inline Hook< void( sdk::CChallengeModeEndNode*, sdk::CBaseEntity* other ) > m_Touch;

		// what AcceptInput tells first: the event, and the end of a run that a level's exit ends.
		static void report_input( sdk::CBaseEntity* entity, const char* input, const sdk::variant_t& value, const sdk::CBaseEntity* activator );
		static void finish_at_exit( sdk::CBaseEntity* entity, const char* input );

		// the demo recorder's.
		static int  StartRecording( sdk::CDemoRecorder* recorder, const char* name, bool continuously );
		static void StopRecording( sdk::CDemoRecorder* recorder );
		static void SetSignonState( sdk::CDemoRecorder* recorder, int state );

		static inline Hook< int( sdk::CDemoRecorder*, const char* name, bool continuously ) > m_StartRecording;
		static inline Hook< void( sdk::CDemoRecorder* ) >                                     m_StopRecording;
		static inline Hook< void( sdk::CDemoRecorder*, int state ) >                          m_SetSignonState;

		static void status_command( const sdk::CCommand& command );

		// the completion of every command add_word_command added.
		static int complete_words( const char* line, CompletionLines::lines_t lines );

		static void trace_command( const sdk::CCommand& command );
		static void challenge_mode_command( const sdk::CCommand& command );
		static void coop_hello_command( const sdk::CCommand& command );
		static void coop_sync_command( const sdk::CCommand& command );
		static void coop_ask_command( const sdk::CCommand& command );
		static void variable_changed( void* variable, const char* old_text, float old_value );

		// scene_depth.h's projection: this frame's shapes for its first 3D view, or for each player's view in split
		// screen.
		static screen_frame_t* scene_frame( void* context, const screen_view_t& area );

		// coop level timing: the game's transition commands, wrapped, and every ConVar change (coop_bridge.cpp).
		static void transition_video_command( const sdk::CCommand& command );
		static void transition_fadeout_command( const sdk::CCommand& command );
		static void intro_video_command( const sdk::CCommand& command );
		static void transition_variable_changed( void* variable, const char* old_text, float old_value );

		// the core loads before the engine: a thread waits for the client module and hooks its FrameStageNotify, whose
		// first call installs the rest (engine_bridge.cpp).
		void watch( );
		void add_problem( const char* text ) noexcept;
		void set_state( bridge_state_t state ) noexcept;

		// print_status' line of the events that can't fire right now.
		void print_events_off( print_fn_t print, void* context ) const;

		// the local player's Steam ID from its player info; context is the bridge.
		static std::uint64_t player_info_steam_id( const void* context );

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
		void hook_run_start( );
		void hook_usercmds( );
		void hook_challenge_mode_end( );
		void find_seconds_taken( );
		void find_player_placement( );
		void find_global_states( );
		void check_found_fields( ) noexcept;
		void turn_off( event_t event, const char* problem ) noexcept;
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

		// the bridge for a hook, read once, as the client may shut down on another thread; null once the hooks are out.
		static EngineBridge* active( ) noexcept {
			EngineBridge* const bridge = m_instance;
			return bridge && !bridge->m_hooks_removed ? bridge : nullptr;
		}

		// bridge_demos.cpp
		void install_demo_recorder( );
		bool recording_without_file( ) const noexcept;
		void recording_failed( );

		// VFileSystem017, fetched the first time a feature needs it.
		sdk::IFileSystem* file_system( );

		// the per-frame and per-tick work.
		void on_frame( );
		void start_pending_challenge( bool at_menu );
		void draw_overlay_without_views( );
		void savestate_frame( bool in_map );
		void end_level( );
		void savestate_loaded( const savestate_trackers_t& trackers );
		void follow_recording( const demo_recording_t& saved );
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
		void        read_late_start( std::int32_t tick );
		void        sample_timer( std::int32_t tick );
		void        apply_cm_timer( const cm_timer_change_t& change, const cm_finish_t& finish = { } );

		// whether the run ends as player reaches the end flags or the exit.
		bool run_ended( std::int32_t player ) const noexcept;

		// the most ticks the next frame may run towards a held start; 0 when the game is there.
		std::int32_t ticks_to_start( ) const noexcept;
		std::int32_t current_tick( ) const noexcept;
		bool         challenge_mode( ) const noexcept;

		// InitiateSinglePlayerPlay at the menu.
		bool start_challenge_session( const char* map );

		// server entities; only valid inside a server call (GameFrame, an input, a touch), while the server runs.
		sdk::CBasePlayer* player_entity( std::int32_t number ) const noexcept;

		// the player's portals placed statistic of this level; 0 when it can't be read.
		std::int32_t portals_placed( std::int32_t number ) const noexcept;

		// whether this process runs the server and its entities may be used.
		bool server_here( ) const noexcept;

		// the server's globals for reading entities; null when not server_here( ).
		const sdk::CGlobalVars* readable_server( ) const noexcept;

		// the same from the map's load on: level_start comes before the server's first tick, which server_here( ) needs.
		const sdk::CGlobalVars* loaded_server( ) const noexcept;

		std::int32_t player_number( const void* entity ) const noexcept;
		float        seconds_taken( ) const noexcept;

		// coop_bridge.cpp
		void install_coop( );
		void connect_guest( bool scoreboard );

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
		void coop_level_resumes( );
		void coop_frame( bool playing );
		void coop_game_frame( );

		// a guest's events, from what its client sees.
		void guest_frame( );

		// bridge_report.cpp
		void report_level( Report& report ) const;
		void report_world_draw( Report& report ) const;

		// bridge_views.cpp: runs act for a split-screen player (0, 1), then goes back to the one before.
		bool act_for( std::int32_t player, bool ( *act )( sdk::IVEngineClient& engine, void* context ),
		              void*        context ) noexcept;
		void on_scoreboard( std::int32_t portals, std::int32_t centiseconds );
		void print_coop_status( print_fn_t print, void* context ) const;
		bool set_user_setting( const char* name, const char* value );

		Events*       m_events{ };
		game_state_t* m_game_state{ };
		status_fn_t   m_status{ };
		void*         m_status_context{ };
		FrameMetrics* m_metrics{ };

		void ( *m_frame_recorded )( ){ };
		trace_fn_t m_trace{ };
		void*      m_trace_context{ };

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

		portal2_modules_t      m_modules;
		Portal2Interfaces      m_interfaces;
		ConsoleCommandRegistry m_commands;
		ConsoleCapture         m_console_capture;
		EngineModConsole       m_mod_console{ m_commands };
		WorldDraw              m_world_draw;
		DebugCommands          m_debug{ *this };
		variable_fn_t          m_variable_listener{ };
		void*                  m_variable_context{ };
		std::uint32_t          m_variable_thread{ };    // the game thread: the only one the listener hears
		bool                   m_variable_callback{ };  // variable_changed is installed
		ScreenLines*           m_screen_lines{ };       // after m_commands: it removes its commands first
		SceneDepth             m_scene_depth;
		std::uint64_t          m_scene_frame{ ~std::uint64_t{} };  // the frame scene_frame last projected
		std::uint8_t           m_scene_view{ };                    // the views scene_frame projected in it
		std::uint8_t           m_logged_slots[ 2 ]{ 0xFF, 0xFF };  // split screen: each view's slot as last logged
		std::uint32_t          m_scene_views{ };                   // SceneDepth::views( ) at the last frame
		std::uint32_t          m_scene_quiet{ };                   // frames since a view reached it, up to 2
		sdk::IVEngineClient*   m_engine_client{ };
		SteamUser              m_steam_user;
		sdk::IMaterialSystem*  m_material_system{ };
		sdk::CGlobalVars*      m_server_globals{ };
		sdk::CGlobalVarsBase** m_client_globals{ };
		sdk::ConVar*           m_bonus_challenge{ };
		sdk::ConVar*           m_cheats{ };                // sv_cheats: p2sr_debug_teleport needs it, as setpos does
		sdk::ConVar*           m_player_avoidance{ };      // portal_use_player_avoidance: on, the robots pass through each other
		sdk::ConVar*           m_cheats_flagged{ };        // sv_cheats_flagged: the session's cheat mark follows it
		bool                   m_starts_single_player{ };  // the front end's start of a map was found
		bool                   m_marks_ui_sounds{ };       // the engine's entry of a sound can be found
		MenuStart              m_challenge_start;          // a chamber that starts once the game is at its menu
		sdk::ConVar*           m_forward_speed{ };
		sdk::ConVar*           m_side_speed{ };

		sdk::CDemoRecorder*                 m_demo_recorder{ };
		const char*                         m_demo_problem{ };
		DemoPlayer                          m_demo_player;
		KeyReleases                         m_key_releases;
		CommandWatch                        m_command_watch;
		Captions                            m_captions;
		ScriptCompiler                      m_script_compiler;
		Aliases                             m_aliases;
		PlayerModel                         m_player_model;
		DemoRecorderData                    m_demo_recorder_data;
		sdk::IFileSystem*                   m_file_system{ };
		SearchPaths                         m_search_paths;
		SaveRedirect                        m_save_redirect;
		AssetMounts                         m_asset_mounts;  // the modpacks' VPKs, out before the file system goes
		sdk::entity_field_t< float >        m_seconds_taken;
		sdk::entity_field_t< std::uint8_t > m_sad_horn;

		char m_challenge_map[ 64 ]{ };  // challenge_at_level_init's map
		bool m_challenge_at_init{ };    // and its value

		// what the stock crosshair's ShouldDraw last answered, for each
		// split-screen slot (only the first outside it): -1 not yet, 0 or 1.
		std::atomic< std::int8_t > m_crosshair_drawn[ 2 ]{ -1, -1 };

		view_centre_t m_view_centres[ 2 ]{ { 0, 0, ~std::uint64_t{} }, { 0, 0, ~std::uint64_t{} } };

		// which events have their hooks in; available( ) also needs the server for the server-only
		// ones, or on a coop guest the guest's own source for them (CoopGuest::fires).
		bool m_hooked[ event_count ]{ };

		// frame and level state.
		LevelTracker    m_level;
		CmTimerTracker  m_cm_timer;
		RunStartHold    m_run_start;
		FinishedCourses m_finished_courses;
		UnsavedMarks    m_unsaved_marks;
		StartHold       m_start_hold;
		Rush            m_rush;

		// instant savestates, and the trackers as each one saw them.
		SavestateService                      m_savestates;
		HeldInput                             m_held_input;     // what a load keeps held
		OnlineGuest                           m_online_guest;   // its connection over a savestate
		std::chrono::steady_clock::time_point m_guest_wait{ };  // when a savestate began to wait for it; none: 0
		bool                                  m_restarts{ };    // the load that waits restarts the level
		savestate_trackers_t                  m_savestate_trackers[ savestates::slot_limit ]{ };
		std::uint64_t                         m_frame{ };
		std::chrono::steady_clock::time_point m_last_frame{ };
		float                                 m_frame_time{ };  // the last frame's length, in seconds

		bool           m_server_active{ };  // GameFrame ran since the level loaded
		bool           m_server_seen{ };    // GameFrame ran since the client connected: the role is host
		std::uint32_t  m_idle_ticks{ };     // GameFrame's calls that simulated nothing
		coop_role_t    m_role{ coop_role_t::none };
		player_state_t m_server_players[ 2 ]{ };
		bool           m_alive[ 2 ]{ };
		GameplayWatch  m_gameplay;
		bool           m_fields_checked{ };      // check_found_fields ran
		bool           m_places_players{ };      // SetAbsOrigin and SetAbsVelocity were found
		bool           m_sets_global_states{ };  // and the functions of the server's global states

		// a floor button's fields weren't found: p2sr_status says so. false.
		bool floor_buttons_unknown( ) noexcept;
		bool m_buttons_unknown{ };

		// what portal_fields reads of each class. weapon_of: -1 without a weapon.
		std::int32_t weapon_of( sdk::CBasePlayer* player ) const noexcept;

		void                     portal_fields( sdk::CBaseEntity* entity, server_entity_t& found ) const noexcept;
		mutable EntityFieldCache m_entity_fields;  // server_entity_field's

		// the gel with the most texels in m_paint_colors, as the player's movement picks it; no_gel
		// (bridge_entities.cpp) without one.
		std::int32_t most_painted( ) const noexcept;

		// paint_at's texels: the engine grows it, and it is kept so a query
		// allocates only when an area has more texels than any before.
		mutable sdk::CUtlVector< std::uint8_t > m_paint_colors{ };

		player_flags_t   m_flags_touched{ };
		std::uint32_t    m_buttons_seen[ 2 ]{ };     // every command's buttons since the last snapshot, per player
		command_source_t m_command_sources[ 2 ]{ };  // set_command_source's, per player
		char             m_demo_name[ 260 ]{ };
		bool             m_demo_waiting{ };     // recording, but its first tick isn't recorded yet
		bool             m_demo_opened{ };      // the last recording got its file
		bool             m_knows_open_file{ };  // CDemoFile::IsOpen was found
		bool             m_playing_demo{ };     // last frame's IsPlayingDemo

		// coop (coop_bridge.cpp).
		CoopPartnerTracker                    m_coop;
		CoopGuest                             m_guest;
		PlayerFade                            m_player_fade;
		std::chrono::steady_clock::time_point m_coop_epoch{ };
		coop_sync_fn_t                        m_coop_sync_listener{ };
		void*                                 m_coop_sync_context{ };
		coop_sync_fn_t                        m_coop_ask_listener{ };
		void*                                 m_coop_ask_context{ };
		sdk::IVEngineServer*                  m_engine_server{ };
		sdk::IVModelInfoClient*               m_model_info{ };
		std::uint32_t                         m_host_poll{ };              // server ticks until the guest's setting is read again
		std::int32_t                          m_scoreboard_portals{ -1 };  // the last ScoreboardTempUpdate
		std::int32_t                          m_scoreboard_centiseconds{ -1 };

		// coop level timing (coop_bridge.cpp).
		CoopLevelTracker   m_coop_level;
		CommandWrap        m_transition_video;    // playvideo_end_level_transition
		CommandWrap        m_transition_fadeout;  // stop_transition_videos_fadeout
		CommandWrap        m_intro_video;         // playvideo_exitcommand_nointerrupt
		const sdk::ConVar* m_primary_fullscreen{ };
		sdk::ConVar*       m_force_user{ };       // in_forceuser: the splitscreen player the keyboard and mouse play
		bool               m_change_callback{ };  // transition_variable_changed is installed

		GameConfig                 m_game_config;
		std::vector< const char* > m_kept_variables;

		// name2, the second splitscreen player's name, and what it had before name_second_player renamed it.
		sdk::ConVar* m_second_name{ };
		std::string  m_second_name_saved;
		int          m_second_name_flags{ };
		bool         m_second_named{ };
	};

}

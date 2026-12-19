#pragma once

#include "callback.h"
#include "config.h"
#include "coop_logic.h"
#include "events.h"
#include "feature_table.h"
#include "game_state.h"
#include "practice_logic.h"
#include "timer/timer.h"

#include <cstddef>
#include <cstdint>

// the practice tools (task 3.6): bookmarks, savestates, noclip, timescale
// and segment loops, each behind its practice_only row (teleports,
// savestates, noclip, timescale, segment_loops). Every tool checks run mode
// first (run_mode::require_practice) and is unavailable on a coop guest,
// where the server isn't in this process, except noclip and bookmarks.
// the game sends a guest's noclip to the host's server, which runs it while
// the host has sv_cheats on, as it has in practice mode (#844; a P2SR host's
// mode is its guest's). a guest keeps its bookmarks here and loads one
// through its P2SR host, whose server moves the guest's player when the host
// is in practice mode too and its Guest bookmarks row allows it (#1040). as
// host a tool moves the host's own player and changes the partner's game
// too, which practice mode allows.
// Savestates are kept in memory (#619): a load takes a moment, shows no
// loading screen and works in challenge mode, where the game refuses to
// save; the timer and the split triggers come back with it. They exist only
// in a game started with Instant savestates (#1019); without them a save or
// load only says what they need (m_instant_problem). Noclip and timescale are the game's
// own commands and need sv_cheats, which the tools turn on only in practice
// mode; switching to run mode puts noclip, host_timescale and sv_cheats back
// as they were. Nothing runs per frame unless a segment loops. Everything on
// the game thread.
namespace p2sr::practice {
	// #269: the tools without the console. their keys are game binds of
	// p2sr_practice <action> on the Controls page (#424).
	inline constexpr const char* bookmark_slot_setting{ "bookmark_slot" };
	inline constexpr const char* timescale_setting{ "practice_timescale" };
	// the savestate slot the save and load savestate actions use.
	inline constexpr const char* savestate_slot_setting{ "savestate_slot" };
	// #309: a loop between two of the map's split zones, picked in Settings.
	inline constexpr const char* split_loop_start_setting{ "split_loop_start" };
	inline constexpr const char* split_loop_end_setting{ "split_loop_end" };
	// #547: custom EHM, the entity slot and the serial Set slot serial asks for.
	inline constexpr const char* ehm_slot_setting{ "ehm_slot" };
	inline constexpr const char* ehm_serial_setting{ "ehm_serial" };
	// #1040: whether a coop guest may load its bookmarks on this host's game.
	inline constexpr const char* guest_bookmarks_setting{ "guest_bookmarks" };
	// #1102: the Session settings rows of the tools that act when used. A
	// row shows its tool's state and does what its bind does; the setting
	// is only the row's place and is never read.
	inline constexpr const char* noclip_row_setting{ "tool_noclip" };
	inline constexpr const char* timescale_row_setting{ "tool_timescale" };
	inline constexpr const char* loop_row_setting{ "tool_segment_loop" };
	inline constexpr const char* bookmark_loop_row_setting{ "tool_loop_bookmarks" };  // #1212

	// RP8 (#1428): the savestate taken when a recorded partner's meeting
	// point is met, past the player's nine, which Retry from meeting point
	// loads.
	inline constexpr std::size_t meeting_slot{ bookmark_slots + 1 };

	// #844: how long a coop host holds sv_cheats on after leaving practice,
	// for its P2SR guest's noclip 0 to arrive (practice_sources_t::m_guest_follows).
	inline constexpr float cheats_hold_seconds{ 2.0f };

	// how an instant savestate's save or load went (#619).
	struct instant_done_t {
		bool        m_load;
		std::size_t m_slot;  // 1 to 9
		bool        m_ok;
		double      m_ms;     // how long it took
		std::size_t m_bytes;  // the memory the savestate takes
		const char* m_error;  // why it failed; empty on success
	};

	struct practice_sources_t {
		Events*             m_events;
		Config*             m_config;
		const game_state_t* m_state;
		const char*         m_user_data;  // where the split trigger sets are

		// the engine, through the client.
		bool ( *m_run )( void* context, const char* command );
		// moves the local player; null arguments keep that part. null: no teleports.
		bool ( *m_teleport )( void* context, const vector_t* position, const vector_t* angles, const vector_t* velocity );
		// an engine console variable as a number; false when it isn't there.
		bool ( *m_cvar )( void* context, const char* name, float& value );
		void ( *m_toast )( void* context, const char* text );  // may be null
		run_mode_t ( *m_mode )( void* context );
		// whether the run's category keeps sv_cheats on (Solo Co-op, #401),
		// so leaving practice leaves it on. null: never.
		bool ( *m_keep_cheats )( void* context );
		// a coop host whose P2SR guest follows its mode (#844): leaving
		// practice holds sv_cheats off for cheats_hold_seconds, so the
		// guest's own noclip 0 reaches the server while it still takes it
		// (the server's noclip needs sv_cheats on). null: never.
		bool ( *m_guest_follows )( void* context );
		// both coop players are on this computer (split screen), so an
		// instant savestate holds both (#771). null: never.
		bool ( *m_splitscreen )( void* context );
		// the row is switched on and its feature available, whatever the mode.
		bool ( *m_row )( void* context, feature_t row );
		// instant savestates (#619): a save or load of slot (1 to 9) at the
		// start of a later frame; Practice::instant_done hears how it went.
		// false when one waits already. m_instant_problem: why they don't
		// work in this session, or what they need, as the player reads it;
		// null when they do. m_instant null: no savestates.
		bool ( *m_instant )( void* context, bool load, std::size_t slot );
		const char* ( *m_instant_problem )( void* context );
		// what comes back with an instant savestate besides the game; null
		// leaves that part as it is.
		timer::Timer*      m_timer;
		triggers::Matcher* m_triggers;
		void*              m_context;

		// a coop guest's bookmarks (#1040). the guest's half: m_host_problem
		// says why its host can't load one now, for the player (null when it
		// can); m_ask_host sends one load, whose answer comes to
		// host_answered, and is false when it didn't go out. the host's half:
		// m_teleport_guest moves the guest's player, null arguments keeping
		// that part. null: a guest's bookmarks are unavailable, and a host
		// refuses its guest's.
		const char* ( *m_host_problem )(void* context){ };
		bool ( *m_ask_host )( void* context, const bookmark_t& bookmark ){ };
		bool ( *m_teleport_guest )( void* context, const vector_t* position, const vector_t* angles, const vector_t* velocity ){ };
		// the restart key's path (#1428): Retry from meeting point before
		// any was met goes back to the level's start. null: it can't.
		bool ( *m_restart )( void* context ){ };
	};

	class Practice {
	public:
		Practice( ) = default;
		~Practice( );
		Practice( const Practice& )            = delete;
		Practice& operator=( const Practice& ) = delete;

		// adds the slot, timescale and loop settings and listens to mode
		// changes and map loads. false when any of that failed.
		bool install( const practice_sources_t& sources );
		void remove( );

		// the console commands; arguments[ 0 ] is the command's name.
		// p2sr_bookmark save|load [1-9]
		void bookmark( int count, const char* const* arguments, print_fn_t print, void* context );
		// p2sr_savestate save|load [1-9]: an instant savestate.
		void savestate( int count, const char* const* arguments, print_fn_t print, void* context );
		// p2sr_noclip [0|1]: toggles without an argument.
		void noclip( int count, const char* const* arguments, print_fn_t print, void* context );
		// p2sr_timescale <0.1 to 10>
		void timescale( int count, const char* const* arguments, print_fn_t print, void* context );
		// p2sr_segment bookmarks <a> <b> | splits <name> <name> | again | stop
		// (a split name may be "first", or "next" for the end: see SplitZones)
		void segment( int count, const char* const* arguments, print_fn_t print, void* context );

		// p2sr_practice <action>, what a key on the Controls page runs: save or
		// load the bookmark or savestate slot from Settings, noclip, switch
		// to and from the practice timescale, restart the segment, or start
		// and stop a loop between bookmarks 1 and 2 or the split zones from
		// Settings, or (#547) ask for the entity slot's serial from Settings
		// at its next removal (custom EHM, through p2sr_slot_serial), or
		// (#1428) retry from the last meeting point or loop between meeting
		// points. what it did is printed and toasted. false for an unknown
		// action.
		bool action( const char* name );

		// the host's half of a coop guest's bookmark (#1040): moves the
		// guest's player to the spot when this player's bookmarks row is on,
		// it is in Practice mode, its Guest bookmarks row allows it and a map
		// runs; otherwise the answer says why not.
		coop_teleport_answer_t guest_load( const vector_t& position, const vector_t& angles, const vector_t& velocity );

		// the guest's half: the host's answer to its latest load, printed and
		// toasted.
		void host_answered( coop_teleport_answer_t answer );

		// why Practice mode couldn't turn sv_cheats on, for p2sr_status; null
		// when it did or it isn't Practice mode.
		const char* cheats_problem( ) const;

		bool looping( ) const noexcept {
			return m_loop.running( );
		}

		// RP8 (#1428): a recorded partner's meeting point was met at the
		// server's tick (exit: the level's exit). an instant savestate of
		// both robots goes to meeting_slot, except at the exit; while
		// meeting points loop, the pass's time is shown and the last one is
		// loaded again instead.
		void meeting_met( bool exit, std::int32_t tick );
		bool looping_meetings( ) const noexcept {
			return m_meet_loop;
		}

		// which loop runs (#1212): one between split zones ends in a zone,
		// one between bookmarks at a spot.
		bool looping_splits( ) const noexcept {
			return m_loop.running( ) && m_loop.segment( ).m_end_is_zone;
		}
		bool looping_bookmarks( ) const noexcept {
			return m_loop.running( ) && !m_loop.segment( ).m_end_is_zone;
		}

		// the tools' state as their rows show it (#1102): noclip switched on
		// by the tools, and the game at another speed than normal (what the
		// Timescale bind switches back from). The timescale reads the game's
		// setting: only while the rows show.
		bool noclipping( ) const noexcept {
			return m_restore.noclip( );
		}
		bool timescaled( ) const;

		// an instant savestate's save or load ran (m_instant): the timer and
		// the split triggers are kept with it, or put back.
		static void instant_done( void* context, const instant_done_t& done );

		// for tests: put back what the tools changed, as switching to run mode does.
		void restore( );
		// the held sv_cheats command (#844) runs now; true when one was held.
		bool        release_cheats( );
		static void on_cheats_hold( void* context, const frame_event_t& event );

	private:
		static void on_mode( void* context, const mode_changed_event_t& event );
		static void on_map( void* context, const map_loaded_event_t& event );
		static void on_frame( void* context, const frame_event_t& event );
		static void save_bookmark_action( void* context );
		static void load_bookmark_action( void* context );
		static void save_savestate_action( void* context );
		static void load_savestate_action( void* context );
		static void restart_segment_action( void* context );
		static void noclip_action( void* context );
		static void timescale_action( void* context );
		static void loop_bookmarks_action( void* context );
		static void loop_splits_action( void* context );
		static void slot_serial_action( void* context );
		static void retry_meeting_action( void* context );
		static void loop_meetings_action( void* context );
		static void on_level_start( void* context, const level_start_event_t& event );
		// an action's message: the console, and a toast the player sees.
		static void action_say( void* context, const char* line );

		// whether the tool may act now; says why not through print. on_guest:
		// the tool works on a coop guest too.
		bool allowed( feature_t row, const char* tool, print_fn_t print, void* context, bool on_guest = false ) const;
		// sv_cheats on, remembering what to put back; false when it couldn't.
		bool cheats_on( print_fn_t print, void* context );
		bool save_bookmark( std::size_t slot, print_fn_t print, void* context );
		bool load_bookmark( std::size_t slot, print_fn_t print, void* context );
		// a coop guest's bookmarks go through its host (#1040): false, and
		// why said, when they can't now.
		bool host_takes_bookmarks( print_fn_t print, void* context ) const;
		bool save_savestate( std::size_t slot, print_fn_t print, void* context );
		bool load_savestate( std::size_t slot, print_fn_t print, void* context );
		// the row allows them and the slot is 1 to 9; false, and why said,
		// while there are no instant savestates.
		bool savestate_ready( std::size_t slot, print_fn_t print, void* context );
		bool request_instant( bool load, std::size_t slot, print_fn_t print, void* context );
		// meeting_slot's savestate on this map, else the level's start.
		bool retry_meeting( print_fn_t print, void* context );
		// stop_control names the bind that ends the loop, for the player.
		bool start_segment( const segment_t& segment, const char* stop_control, print_fn_t print, void* context );
		// the loop between the zone rules named start and end (or the
		// SplitZones choices) of the map's split set.
		bool start_split_segment( const char* start, const char* end, print_fn_t print, void* context );
		// the map's split zones for the Loop start split and Loop end split
		// choices; read from disk, so only on a map load or an action.
		void         refresh_zones( const char* map );
		bool         to_segment_start( );
		void         stop_segment( );
		setting_id_t find_or_add( const setting_info_t& info );
		// the bookmark the save and load actions use, 1 to 9.
		std::size_t bookmark_slot( ) const noexcept;
		// the savestate the save and load savestate actions use, 1 to 9.
		std::size_t savestate_slot( ) const noexcept;

		practice_sources_t m_sources{ };
		bool               m_installed{ };
		Bookmarks          m_bookmarks;
		SegmentLoop        m_loop;
		Restore            m_restore;
		bool               m_listening_frame{ };
		char               m_held_cheats[ Restore::command_length ]{ };  // "" while none is held
		float              m_cheats_hold{ };                             // seconds left to hold it
		bool               m_cheats_failed{ };                           // at the switch to Practice mode
		setting_id_t       m_slot_setting{ invalid_setting };
		setting_id_t       m_savestate_slot_setting{ invalid_setting };
		setting_id_t       m_timescale_setting{ invalid_setting };
		SplitZones         m_zones;
		setting_id_t       m_loop_start_setting{ invalid_setting };
		setting_id_t       m_loop_end_setting{ invalid_setting };
		setting_id_t       m_ehm_slot_setting{ invalid_setting };
		setting_id_t       m_ehm_serial_setting{ invalid_setting };
		setting_id_t       m_guest_bookmarks_setting{ invalid_setting };                                                // #1040
		setting_id_t       m_tool_settings[ 4 ]{ invalid_setting, invalid_setting, invalid_setting, invalid_setting };  // #1102, #1212: the tool rows
		std::size_t        m_host_load_slot{ };                                                                         // the guest's load its host hasn't answered; 0: none

		// each instant savestate's map, timer and split triggers (#619).
		struct instant_slot_t {
			char                          m_map[ max_map_name ];
			timer::timer_snapshot_t       m_timer;
			triggers::Matcher::progress_t m_triggers;
		};
		std::array< instant_slot_t, meeting_slot > m_instant_slots{ };  // and meeting_slot's
		bool                                       m_meet_loop{ };      // a segment loops between meeting points (#1428)
		std::int32_t                               m_meet_tick{ };      // the server tick the last meeting point was met at
		print_fn_t                                 m_instant_print{ };
		void*                                      m_instant_print_context{ };
	};
}

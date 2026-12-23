#pragma once

#include "callback.h"
#include "config.h"
#include "bridge/coop_logic.h"
#include "events.h"
#include "feature_table.h"
#include "game_state.h"
#include "practice_logic.h"
#include "run/route_line.h"
#include "run/timer.h"

#include <array>
#include <cstddef>
#include <cstdint>

// the practice tools, each behind its practice_only feature row. switching to run mode puts back everything they
// changed; nothing runs per frame unless a segment loops. in coop the server is the host's game: a guest's noclip goes
// to it, their bookmarks through its P2SR host, and most other tools are unavailable. game thread only.
namespace p2sr::practice {
	// ---- settings -------------------------------------------------------------------

	// the bookmark slot and the practice timescale, for the keys on the Keys & mouse page.
	inline constexpr const char* bookmark_slot_setting{ "bookmark_slot" };
	inline constexpr const char* timescale_setting{ "practice_timescale" };

	// the savestate slot the save and load savestate actions use.
	inline constexpr const char* savestate_slot_setting{ "savestate_slot" };

	// a loop between two of the map's split zones, picked in Settings.
	inline constexpr const char* split_loop_start_setting{ "split_loop_start" };
	inline constexpr const char* split_loop_end_setting{ "split_loop_end" };

	// custom EHM, the entity slot and the serial Set slot serial asks for.
	inline constexpr const char* ehm_slot_setting{ "ehm_slot" };
	inline constexpr const char* ehm_serial_setting{ "ehm_serial" };

	// whether a coop guest may load its bookmarks on this host's game.
	inline constexpr const char* guest_bookmarks_setting{ "guest_bookmarks" };

	// whether it may save and load this host's savestates, which takes both players back.
	inline constexpr const char* guest_savestates_setting{ "guest_savestates" };

	// the tools' rows on the Session settings panel. a row shows its tool's state
	// and does what its bind does; the setting itself is never read.
	inline constexpr const char* noclip_row_setting{ "tool_noclip" };
	inline constexpr const char* timescale_row_setting{ "tool_timescale" };
	inline constexpr const char* loop_row_setting{ "tool_segment_loop" };
	inline constexpr const char* bookmark_loop_row_setting{ "tool_loop_bookmarks" };

	// how long a coop host holds sv_cheats on after leaving practice,
	// for its P2SR guest's noclip 0 to arrive (practice_sources_t::m_guest_follows).
	inline constexpr float cheats_hold_seconds{ 2.0f };

	// ---- what the tools need ----------------------------------------------------------

	// how an instant savestate's save or load went.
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
		bool ( *m_teleport )( void* context, const vector_t* position, const vector_t* angles,
		                      const vector_t* velocity );

		// whether the player flies (EngineBridge::player_noclips): false, with on left alone, when the game doesn't
		// say. null: never.
		bool ( *m_noclips )( void* context, bool& on );

		// an engine console variable as a number; false when it isn't there.
		bool ( *m_cvar )( void* context, const char* name, float& value );
		void ( *m_toast )( void* context, const char* text );  // may be null
		run_mode_t ( *m_mode )( void* context );

		// whether the run's category keeps sv_cheats on (Solo Co-op), so leaving
		// practice leaves it on. null: never.
		bool ( *m_keep_cheats )( void* context );

		// a coop host whose P2SR guest follows its mode: sv_cheats then stays on for
		// cheats_hold_seconds after practice, as the server's noclip needs it for the
		// guest's own noclip 0. null: never.
		bool ( *m_guest_follows )( void* context );

		// both coop players are on this computer (split screen), so an instant
		// savestate holds both. null: never.
		bool ( *m_splitscreen )( void* context );

		// the row is switched on and its feature available, whatever the mode.
		bool ( *m_row )( void* context, feature_t row );

		// a takeover's run plays the player: nothing of them may be saved or changed until they have the controls.
		// null: never.
		bool ( *m_run_plays )( void* context );

		// instant savestates: a save or load of slot (1 to 9) at the start of a later
		// frame; Practice::instant_done hears how it went. false when one waits
		// already. null: no savestates.
		bool ( *m_instant )( void* context, bool load, std::size_t slot );

		// the save or load that still waits doesn't run; instant_done hears why. null where m_instant is.
		void ( *m_drop_instant )( void* context, const char* why );

		// why instant savestates don't work in this session, or what they need, for
		// the player; null when they work.
		const char* ( *m_instant_problem )( void* context );

		// what comes back with an instant savestate besides the game; null leaves
		// that part as it is.
		timer::Timer*          m_timer;
		triggers::Matcher*     m_triggers;
		route_line::RouteLine* m_route_line;

		void* m_context;

		// a coop guest's own half: why its host can't load a bookmark now, for the
		// player (null when it can), and sending one load, whose answer comes to
		// host_answered. null: a guest's bookmarks are unavailable.
		const char* ( *m_host_problem )(void* context){ };
		bool ( *m_ask_host )( void* context, const bookmark_t& bookmark ){ };

		// the host's half: moves the guest's player; null arguments keep that part.
		// null: its guest's bookmarks are refused.
		bool ( *m_teleport_guest )( void* context, const vector_t* position, const vector_t* angles,
		                            const vector_t* velocity ){ };

		// savestates in online coop. either player: why they can't be used with this partner, for the player;
		// null when they can. null: they can't.
		const char* ( *m_partner_problem )(void* context){ };

		// a guest's: asks the host for one; its answer comes to savestate_answered.
		bool ( *m_ask_savestate )( void* context, bool load, std::size_t slot ){ };

		// the host's: tells its guest what became of one. false when the guest can't be told.
		bool ( *m_tell_guest )( void* context, coop_savestate_news_t news, std::size_t slot, const char* why ){ };
	};

	class Practice {
	public:
		Practice( ) = default;
		~Practice( );
		Practice( const Practice& )            = delete;
		Practice& operator=( const Practice& ) = delete;

		// adds the settings and listens to mode changes and map loads. false when
		// any of that failed.
		bool install( const practice_sources_t& sources );
		void remove( );

		// what is kept with each instant savestate: its map, timer, split triggers and place on the route line.
		struct instant_slot_t {
			char                          m_map[ max_map_name ];
			timer::timer_snapshot_t       m_timer;
			triggers::Matcher::progress_t m_triggers;
			route_line::place_t           m_route_place;
		};

		void keep_with_savestate( instant_slot_t& kept );
		void bring_back( const instant_slot_t& kept );

		// -- the console commands; arguments[ 0 ] is the command's name --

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

		// what a key on the Keys & mouse page runs: p2sr_save, p2sr_load, p2sr_mark and p2sr_goto [1-9],
		// p2sr_timescale [0.1 to 10], p2sr_retry and p2sr_loop. without a value it takes the slot or timescale from
		// Settings. what it did is printed and toasted. false for an unknown action.
		bool action( const char* name, const char* value = "" );

		// -- a coop guest's bookmarks --

		// the host's half of a coop guest's bookmark: moves the guest's player to the spot when this player's
		// bookmarks row is on, it is in Practice mode, its Guest bookmarks row allows it and a map runs; otherwise the
		// answer says why not.
		coop_teleport_answer_t guest_load( const vector_t& position, const vector_t& angles, const vector_t& velocity );

		// the guest's half: the host's answer to its latest load, printed and
		// toasted.
		void host_answered( coop_teleport_answer_t answer );

		// -- savestates in online coop --

		// the host's half: saves or loads slot (1 to 9) for its guest at the start of a later frame, when
		// this player's savestates and its Guest savestates row allow it; otherwise the answer says why not.
		coop_savestate_reply_t guest_savestate( bool load, std::size_t slot );

		// the guest's half: the host's answer to its latest request, printed and toasted when it is a no.
		void savestate_answered( coop_savestate_answer_t answer, const char* why );

		// the guest's half: the host saved or loaded slot. this player's timer and splits are kept or put back
		// with it, and a toast says whose it was.
		void host_savestate( coop_savestate_news_t news, std::size_t slot, const char* why );

		// -- state, for p2sr_status and the tools' rows --

		// why Practice mode couldn't turn sv_cheats on, for p2sr_status; null
		// when it did or it isn't Practice mode.
		const char* cheats_problem( ) const;

		// sv_cheats on, remembering what to put back; false when it couldn't, which print hears.
		bool cheats_on( print_fn_t print, void* context );

		bool looping( ) const noexcept {
			return m_loop.running( );
		}

		// which loop runs: one between split zones ends in a zone,
		// one between bookmarks at a spot.
		bool looping_splits( ) const noexcept {
			return m_loop.running( ) && m_loop.segment( ).m_end_is_zone;
		}

		bool looping_bookmarks( ) const noexcept {
			return m_loop.running( ) && !m_loop.segment( ).m_end_is_zone;
		}

		// the player flies, whoever switched it on. a coop guest's game doesn't know, so there it is what the tools
		// did last.
		bool noclipping( ) const;

		// the game runs at another speed than normal, which the Timescale bind switches
		// back from. asks the game, so only while the rows show.
		bool timescaled( ) const;

		// an instant savestate's save or load ran (m_instant): the timer and
		// the split triggers are kept with it, or put back.
		static void instant_done( void* context, const instant_done_t& done );

	private:
		// says a line where the command or action wants it; print may be null.
		static void say( print_fn_t print, void* context, const char* line );

		// install( )'s settings; false when one couldn't be added.
		bool add_settings( Config& config );
		void add_tool_settings( Config& config );
		void add_loop_settings( Config& config );
		void add_server_settings( Config& config );

		void on_mode( const mode_changed_event_t& event );
		void on_map( const map_loaded_event_t& event );
		void on_frame( const frame_event_t& event );
		void on_cheats_hold( const frame_event_t& event );

		// what the keys do, by the names action( ) knows; value is "" where the command had none.
		void save_bookmark_action( const char* value );
		void load_bookmark_action( const char* value );
		void save_savestate_action( const char* value );
		void load_savestate_action( const char* value );
		void restart_segment_action( const char* value );
		void noclip_action( const char* value );
		void timescale_action( const char* value );
		void loop_bookmarks_action( const char* value );
		void loop_splits_action( const char* value );
		void slot_serial_action( const char* value );
		bool stop_running_loop( );

		// the slot a command names, else the one its setting holds; 0, and why said, for one that isn't 1 to 9.
		std::size_t chosen_slot( const char* value, setting_id_t setting );

		// an action's message: the console, and a toast the player sees. action_print
		// is the same as a print function whose context is this object.
		void                    action_say( const char* line );
		static const print_fn_t action_print;

		// whether the tool may act now; says why not through print. on_guest:
		// the tool works on a coop guest too.
		bool allowed( feature_t row, const char* tool, print_fn_t print, void* context, bool on_guest = false ) const;

		// whether the player flies, or could in a guest's game, which doesn't know.
		bool may_noclip( ) const;

		// puts back what the tools changed, as switching to run mode does.
		void restore( );

		// keeps sv_cheats on a moment longer: command, which puts it back, runs later.
		// false when it can't wait.
		bool hold_cheats( const char* command );

		// the held command runs now, when there is one.
		void release_cheats( );

		bool save_bookmark( std::size_t slot, print_fn_t print, void* context );
		bool load_bookmark( std::size_t slot, print_fn_t print, void* context );

		// a coop guest's bookmarks go through its host: false, and
		// why said, when they can't now.
		bool host_takes_bookmarks( print_fn_t print, void* context ) const;

		// saves or loads a savestate, or asks the host to; says why not.
		bool use_savestate( bool load, std::size_t slot, print_fn_t print, void* context );
		bool ask_host_for( bool load, std::size_t slot, print_fn_t print, void* context );

		// the partner is on another computer.
		bool online( ) const;

		// slot was saved on this map.
		bool saved_here( std::size_t slot ) const;

		// why savestates don't work in this session, for the player; null when they do.
		const char* savestates_problem( ) const;

		// one ran, here for this player or its guest.
		void savestate_finished( const instant_done_t& done );
		void tell_guest( const instant_done_t& done );

		// the one the guest asked for didn't happen. host_says: the host's own words, when there is no reason.
		void asked_failed( const char* reason, const char* host_says );

		// what p2sr_segment does. start and end are bookmark numbers, or split rules'
		// names (or the SplitZones choices).
		void restart_segment( print_fn_t print, void* context );
		void start_bookmark_segment( const char* start, const char* end, print_fn_t print, void* context );
		void start_split_segment( const char* start, const char* end, print_fn_t print, void* context );

		// stop_control names the bind that ends the loop, for the player.
		void start_segment( const segment_t& segment, const char* stop_control, print_fn_t print, void* context );
		bool to_segment_start( );
		void stop_segment( );

		// the map's split zones for the Loop start split and Loop end split
		// choices; read from disk, so only on a map load or an action.
		void refresh_zones( const char* map );

		practice_sources_t m_sources{ };
		bool               m_installed{ };

		// the tools' own state.
		Bookmarks   m_bookmarks;
		SegmentLoop m_loop;
		bool        m_listening_frame{ };
		SplitZones  m_zones;
		std::size_t m_host_load_slot{ };  // the guest's load its host hasn't answered; 0: none

		// the instant savestates, and where the one being made or loaded reports to.
		std::array< instant_slot_t, bookmark_slots > m_instant_slots{ };
		print_fn_t                                   m_instant_print{ };
		void*                                        m_instant_print_context{ };
		bool                                         m_instant_for_guest{ };  // the guest asked for it

		// what this guest asked its host for; slot 0: nothing.
		struct asked_t {
			std::size_t m_slot;
			bool        m_load;
		};
		asked_t m_asked{ };

		// what leaving practice puts back.
		Restore m_restore;
		char    m_held_cheats[ Restore::command_length ]{ };  // "" while none is held
		float   m_cheats_hold{ };                             // seconds left to hold it
		bool    m_cheats_failed{ };                           // at the switch to Practice mode

		// the settings.
		setting_id_t m_slot_setting{ invalid_setting };
		setting_id_t m_savestate_slot_setting{ invalid_setting };
		setting_id_t m_timescale_setting{ invalid_setting };
		setting_id_t m_loop_start_setting{ invalid_setting };
		setting_id_t m_loop_end_setting{ invalid_setting };
		setting_id_t m_ehm_slot_setting{ invalid_setting };
		setting_id_t m_ehm_serial_setting{ invalid_setting };
		setting_id_t m_guest_bookmarks_setting{ invalid_setting };
		setting_id_t m_guest_savestates_setting{ invalid_setting };

		// the tool rows: noclip, timescale, loop between splits, loop between bookmarks.
		setting_id_t m_tool_settings[ 4 ]{ invalid_setting, invalid_setting, invalid_setting, invalid_setting };
	};
}

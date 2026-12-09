#pragma once

#include "bridge_logic.h"
#include "callback.h"
#include "config.h"
#include "demos/demo_lag.h"
#include "demos/demo_positions.h"
#include "demos/demo_signals.h"
#include "demos/demo_usercmds.h"
#include "demos/demo_values.h"
#include "events.h"
#include "game_state.h"
#include "robot.h"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <string>
#include <thread>
#include <vector>

// practising a coop map with a recorded partner (#775, #797): Solo Co-op on
// the map, where the other robot replays a board run's partner from its
// demo: the run chosen on the Board tab, else the WR. The partner runs the
// demo's recorded inputs (demos/demo_usercmds.h) through the engine's
// command source (#796). Within the pull-back distance of where the demo had
// it, its velocity is steered back to the recorded path each tick; further,
// it is moved back there at once with the recorded angles and velocity, and
// a short notice says so unless that is turned off (#853). It pings, counts
// down and taunts where its runner did (#856), unless that is turned off:
// the demo's signals (demos/demo_signals.h) become the partner's own
// commands as the second split-screen player. Before a recorded
// press of attack, attack2 or use, it is put exactly where the run had it,
// so the shot or use starts from the recorded eye. All of it runs on the
// server's clock (#852): each recorded command
// carries the server's tick its client made it for, and each position the
// tick of the command before it. A guest's commands ran on the run's
// server a round trip after that tick, which its demo's packets tell (#912,
// demos/demo_lag.h), so they run that much later here. The
// server's tick since the level
// started is as far into the run as that, so a savestate load, a restart
// or the player's death needs nothing of its own. The partner belongs to
// the session, not to one map (#854): while it is on, every coop map that
// loads arms it for that map; a single-player map, the menu, run mode or
// the feature off ends it. The player picks their robot (#855): the setting
// stores the partner's, which plays from the demo of the runner who was
// that robot; an orange partner takes its runner's name on the coop
// scoreboard. It drives a player and teleports it: practice
// only. Nothing allocates per frame; each map's demo is read once, on a
// thread of its own.
namespace p2sr::recorded_partner {
	inline constexpr const char* robot_setting{ "recorded_partner_robot" };
	inline constexpr const char* reach_setting{ "recorded_partner_reach" };
	inline constexpr const char* cue_setting{ "recorded_partner_cue" };
	inline constexpr const char* pings_setting{ "recorded_partner_pings" };

	// the pull-back distance's default, in units: about half a player's width
	// past where inputs alone keep it.
	inline constexpr std::int32_t default_reach{ 16 };
	// the fewest ticks between two notices of a pull-back.
	inline constexpr std::int32_t cue_ticks{ 120 };
	// the ticks a steered partner takes to close the distance left.
	inline constexpr std::int32_t steer_ticks{ 4 };
	// the buttons whose press puts the partner on its run first.
	inline constexpr std::uint32_t sync_buttons{ button_attack | button_attack2 | button_use };

	// ---- the timeline: the run's server clock ---------------------------------

	// the run's server tick where it starts: a demo ends with its run, so its
	// last packet's server tick less the run's final time. the first packet's
	// without a time or when the demo starts later than that; -1 without any.
	std::int32_t run_start_tick( const std::vector< demos::server_tick_t >& ticks, std::int32_t final_ticks ) noexcept;

	// the run's server tick for ours: as far into the run as the server is
	// into the level.
	std::int32_t run_tick_for( std::int32_t server_tick, std::int32_t level_start, std::int32_t run_start ) noexcept;

	// puts a demo's commands and moments on the run's server clock: a
	// command's tick becomes the tick the run's server ran it on, its
	// tick_count plus lag (demos::command_lag: a guest's ran a round trip
	// late, #912), a moment's the tick of the command before it, each sorted
	// by it (the file's order among equal ones). commands of another slot or
	// without a tick_count, and moments before any command, are left out.
	void to_run_clock( std::vector< demos::demo_usercmd_t >& commands, std::vector< demos::demo_moment_t >& moments, std::int32_t lag = 0 );

	// where the run had the partner at a tick: between two moments, the
	// position in between and the velocity of that step (a guest's demo has a
	// moment every 3 or 4 ticks); the angles of the moment before. across a
	// portal (a step faster than a player can move) the moment before it,
	// with m_portal. the first moment before the first, the last after the
	// last; false without any.
	struct path_t {
		vector_t m_position;
		vector_t m_velocity;
		vector_t m_angles;
		bool     m_portal;
	};
	bool path_at( const std::vector< demos::demo_moment_t >& moments, std::int32_t tick, path_t& path ) noexcept;

	// the partner is further than reach from where the demo had it; with
	// reach 0 always, so it follows the recorded positions.
	bool drifted( const vector_t& position, const vector_t& recorded, std::int32_t reach ) noexcept;

	// the velocity that steers the partner back to its run: the recorded one,
	// plus the distance left spread over steer_ticks.
	vector_t steer_velocity( const vector_t& position, const path_t& path ) noexcept;

	// a recorded command presses attack, attack2 or use, which the one before
	// it (null for none) didn't hold: the partner is put on its run first.
	bool syncs( const demos::usercmd_t& command, const demos::usercmd_t* before ) noexcept;

	// a recorded command's inputs for the engine (the weapon stays the
	// player's own: it names an entity of the recording's game).
	void command_from( const demos::usercmd_t& recorded, player_command_t& command ) noexcept;

	// the split-screen player a robot is: blue the first, orange the second.
	inline std::int32_t robot_slot( robot_t robot ) noexcept {
		return robot == robot_t::blue ? 0 : 1;
	}

	// ---- pings, countdowns and taunts (#856) -----------------------------------

	// a signal of the run as the console line the partner plays it with.
	struct partner_signal_t {
		std::int32_t m_tick;  // the run's server tick
		std::string  m_command;
	};

	// how far behind its tick a signal still plays (after a jump it doesn't).
	inline constexpr std::int32_t signal_late_ticks{ 3 };
	// how far a ping without a place looks for one, in units.
	inline constexpr float point_reach{ 8192.0f };

	// the console line for one of the demo's signals, sent as the
	// split-screen player slot (0, 1): a ping or a taunt as cmd<n> signify or
	// taunt, as the game's own menus send them (docs/re/coop.md). a ping
	// whose place the demo doesn't have looks along angles (the run's view
	// at its tick) from the partner's eye with a VScript trace, which then
	// sends the ping. false for a signal the game wouldn't take.
	bool signal_command( const demos::demo_signal_t& signal, std::int32_t slot, const vector_t& angles, std::string& command );

	// the first signal at or after a tick; signals in tick order.
	std::size_t first_signal( const std::vector< partner_signal_t >& signals, std::int32_t tick ) noexcept;

	// ---- the feature --------------------------------------------------------------

	// how far the partner's demo got, as the boards answer.
	enum class demo_state_t : std::uint8_t {
		unknown,      // the boards don't know the map's runs yet
		downloading,  // its demo is on its way
		ready,        // downloaded
		no_demo,      // the run has no demo of that robot
		failed,       // offline, or it couldn't be downloaded
	};

	struct sources_t {
		Events* m_events;
		Config* m_config;
		// the demo of the player who was robot in the map's chosen run (else
		// its WR): path gets the file once ready, ticks the run's time. the
		// first ask starts the download.
		demo_state_t ( *m_demo )( void* context, const char* map, robot_t robot, char* path, std::size_t size, std::int32_t* ticks );
		// the engine's command source and teleport for one player (0, 1).
		bool ( *m_set_source )( void* context, std::int32_t player, command_source_fn_t source, void* source_context );
		bool ( *m_teleport )( void* context, std::int32_t player, const vector_t* position, const vector_t* angles, const vector_t* velocity );
		run_command_fn_t m_run;  // a console command
		void ( *m_toast )( void* context, const char* text );
		// the second splitscreen player's name on the coop scoreboard; null
		// gives it back. optional.
		bool ( *m_name )( void* context, const char* name );
		void* m_context;
	};

	class RecordedPartner {
	public:
		RecordedPartner( ) = default;
		~RecordedPartner( );
		RecordedPartner( const RecordedPartner& )            = delete;
		RecordedPartner& operator=( const RecordedPartner& ) = delete;

		// adds the settings and listens to the events.
		bool install( const sources_t& sources );
		void remove( );

		// off: a partner in play stops, and none starts.
		void set_enabled( bool enabled );
		bool enabled( ) const noexcept {
			return m_enabled;
		}
		bool installed( ) const noexcept {
			return m_installed;
		}

		// a coop map is about to start in Solo Co-op with a partner from
		// the boards, and a session with it begins: each coop map that loads
		// next arms it for that map. false when off or the map isn't coop.
		// the caller starts the map and has switched to practice mode.
		bool arm( const char* map );

		// the session ends: the partner stops and the player's own robot
		// keeps its controls.
		void stop( );

		// a recorded-partner session is on.
		bool session( ) const noexcept {
			return m_session;
		}

		// the menu just ended a session and no map loaded since: the end
		// screen's Next chamber carries it on.
		bool left_to_menu( ) const noexcept {
			return m_left_to_menu;
		}

		// a partner is set up for the map (its demo may still be on its way).
		bool armed( ) const noexcept {
			return m_map[ 0 ] != '\0';
		}

		// pull-backs since the partner started.
		std::uint32_t pull_backs( ) const noexcept {
			return m_pull_backs;
		}

		// hard syncs (shots and uses) since the partner started.
		std::uint32_t hard_syncs( ) const noexcept {
			return m_syncs;
		}

		// for the Practice screen (#857), in partner_run.cpp: the robot the
		// player plays (You play; the partner plays the other), and how far
		// the demo the partner would play on a map got. asking starts its
		// download, unless the partner in play still waits for another map's.
		robot_t      player_robot( ) const noexcept;
		void         set_player_robot( robot_t robot );
		demo_state_t demo( const char* map ) const;

	private:
		static void on_map_loaded( void* context, const map_loaded_event_t& event );
		static void on_level_start( void* context, const level_start_event_t& event );
		static void on_mode( void* context, const mode_changed_event_t& event );
		static void on_frame( void* context, const frame_event_t& event );
		static void on_portal( void* context, const portal_placed_event_t& event );
		static bool command_for( void* context, std::int32_t tick, player_command_t& command );

		bool         arm_map( const char* map );
		void         drop( );
		void         frame( const game_state_t& state );
		void         fetch( );
		void         take_loaded( );
		void         follow( const game_state_t& state );
		void         sync( const demos::demo_usercmd_t& recorded );
		void         join_loader( );
		void         name_partner( );
		void         unname( );
		void         say( const char* text );
		void         signal( std::int32_t tick );
		setting_id_t find_or_add( const setting_info_t& info );

		sources_t    m_sources{ };
		bool         m_installed{ };
		bool         m_enabled{ };
		setting_id_t m_robot_setting{ invalid_setting };
		setting_id_t m_reach_setting{ invalid_setting };
		setting_id_t m_cue_setting{ invalid_setting };
		setting_id_t m_pings_setting{ invalid_setting };

		// the session: on from arm, a level of it started (the menu ends
		// it only then), ended by the menu.
		bool m_session{ };
		bool m_session_started{ };
		bool m_left_to_menu{ };

		// the partner in play: its map, robot and demo, and where it stands.
		char          m_map[ max_map_name ]{ };
		robot_t       m_robot{ robot_t::orange };
		bool          m_fetching{ };
		bool          m_source_set{ };
		std::int32_t  m_final_ticks{ };
		std::int32_t  m_level_start{ -1 };  // the server's tick the level started on
		std::int32_t  m_run_start{ -1 };    // the run's server tick it started on
		std::int32_t  m_last_command{ };    // the run's server tick of its last command
		std::int32_t  m_last_tick{ -1 };    // the server tick last followed
		std::int32_t  m_last_cue{ };
		std::int32_t  m_last_sync{ -1 };  // the run's tick of the last command synced for
		vector_t      m_partner_at{ };    // where the partner was at the last server tick
		bool          m_ended{ };
		char          m_runner[ 64 ]{ };  // who recorded the demo, from its header
		bool          m_named{ };         // the scoreboard names the partner after them
		std::uint32_t m_pull_backs{ };
		std::uint32_t m_syncs{ };

		std::vector< demos::demo_usercmd_t > m_commands;
		std::vector< demos::demo_moment_t >  m_moments;
		std::vector< partner_signal_t >      m_signals;
		std::size_t                          m_next_signal{ };
		std::int32_t                         m_signal_tick{ -1 };  // the run's tick signals were played to

		// the demo is read here, then taken on the game thread.
		std::thread                          m_loader;
		std::atomic< bool >                  m_loaded{ };
		bool                                 m_load_ok{ };
		std::string                          m_load_path;
		std::int32_t                         m_load_run_start{ -1 };
		std::int32_t                         m_load_lag{ -1 };
		char                                 m_load_runner[ 64 ]{ };
		std::vector< demos::demo_usercmd_t > m_load_commands;
		std::vector< demos::demo_moment_t >  m_load_moments;
		std::vector< partner_signal_t >      m_load_signals;
	};
}

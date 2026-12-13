#pragma once

#include "callback.h"
#include "config.h"
#include "events.h"
#include "game_state.h"
#include "map_gates.h"
#include "replay.h"
#include "view_check.h"
#include "robot.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// practising a coop map with a recorded partner (#775, #797): Solo Co-op on
// the map, where the other robot replays a board run's partner from its
// demo: the run chosen on the Board tab, else the WR. The partner runs the
// demo's recorded inputs (demos/demo_usercmds.h) through the engine's
// command source (#796), and each server tick it is placed where its run
// was with the game's own movement for it off (#1108). Without the engine's
// placement, within the pull-back distance of where the demo had it its
// velocity is steered back to the recorded path each tick; further, it is
// moved back there at once with the recorded angles and velocity, and a
// short notice says so unless that is turned off (#853). It pings, counts
// down and taunts where its runner did (#856), unless that is turned off:
// the demo's signals (demos/demo_signals.h) become the partner's own
// commands as the second split-screen player. Before a recorded
// press of attack, attack2 or use, it is put exactly where the run had it,
// so the shot or use starts from the recorded eye. What it lets go of is put
// on the run's recorded path until it comes to rest where the run's did
// (#914): the demo's entities say what the run's partner carried
// (demos/demo_carried.h). All of it runs on the
// server's clock (#852): each recorded command
// carries the server's tick its client made it for, and each position the
// tick of the command before it. A guest's commands ran on the run's
// server a round trip after that tick, which its demo's packets tell (#912,
// demos/demo_lag.h), so they run that much later here. The
// server's tick since the level
// started is as far into the run as that, so a savestate load, a restart
// or the player's death needs nothing of its own. All of that is one
// player's Replay (replay.h, #915), which the test mode's drive uses too.
// The partner belongs to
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
	inline constexpr const char* wait_setting{ "recorded_partner_wait" };
	inline constexpr const char* skip_setting{ "recorded_partner_skip" };
	// #1102: its Session settings row, which shows whether a partner plays
	// and starts or stops one; only the row's place, never read.
	inline constexpr const char* row_setting{ "tool_recorded_partner" };

	// the pull-back distance's default, in units: about half a player's width
	// past where inputs alone keep it.
	inline constexpr std::int32_t default_reach{ 16 };
	// the fewest ticks between two notices of a pull-back.
	inline constexpr std::int32_t cue_ticks{ 120 };
	// a pull-back is shown on screen only when it moves the partner this far,
	// in units (#965): the many short ones where a run hops are only counted
	// and said at the end.
	inline constexpr float big_pull_back{ 256.0f };
	// after this many server ticks (10 s) of one wait a notice says what the
	// partner waits for (#966).
	inline constexpr std::int32_t wait_cue_ticks{ 600 };

	// Wait for me (#966), off by default until it is reliable: the Settings row, and the Practice
	// screen's while the partner has added it.
	setting_info_t wait_setting_info( ) noexcept;
	// Skip ahead to me (#967), off by default until it is reliable: the same rows. with the
	// player waiting at a gate the partner hasn't got to, it skips ahead
	// along its run (Replay::set_skip).
	setting_info_t skip_setting_info( ) noexcept;

	// the split-screen player a robot is: blue the first, orange the second.
	inline std::int32_t robot_slot( robot_t robot ) noexcept {
		return robot == robot_t::blue ? 0 : 1;
	}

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
		// one of the server's entities, and a teleport of it, for what the
		// partner drops (#914): optional; without them a dropped object goes
		// where the inputs put it. problem says once why it can't be moved.
		entity_fn_t m_entity;
		bool ( *m_move )( void* context, std::int32_t index, const vector_t* position, const vector_t* angles, const vector_t* velocity );
		void ( *m_problem )( void* context, const char* why );
		void* m_context;
		// the ticks our challenge mode timer has counted, -1 when it isn't
		// running (#916): the run plays where its timer had counted as
		// many. optional.
		std::int32_t ( *m_timer_ticks )( void* context );
		// the client's view of a split-screen player (#931): the partner's
		// is set to the run's each frame, so its model aims where the
		// runner looked. optional.
		bool ( *m_set_view )( void* context, std::int32_t player, const vector_t& angles );
		// placement every tick and the player's own movement (#1108);
		// optional, as in replay_sources_t.
		bool ( *m_place )( void* context, std::int32_t player, const vector_t& position, const vector_t& velocity );
		bool ( *m_set_moves )( void* context, std::int32_t player, bool moves );
		// test mode only: what the client has for a player's view, and the
		// eye angles the server sent for it, checked against the run.
		bool ( *m_client_view )( void* context, std::int32_t player, vector_t& angles );
		bool ( *m_sent_eye_angles )( void* context, std::int32_t player, vector_t& angles );
		// the folder of the per-map gate lists (map_gates.h, #966): the
		// shipped trigger sets'. optional.
		const char* m_gates_folder;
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

		// the split-screen player the partner drives: -1 while none is armed.
		std::int32_t slot( ) const noexcept {
			return armed( ) ? robot_slot( m_robot ) : -1;
		}

		// the partner on map, its demo taken: the run's server ticks of its
		// start (its timer's, when the demo has it) and of its last command.
		// false otherwise.
		bool run_clock( const char* map, std::int32_t& run_start, std::int32_t& last_command ) const noexcept;

		// test mode (#967): the partner in play waits ticks server ticks at
		// into ticks into its run, slower than its run, so the player gets
		// ahead of it. false, saying why, without its demo.
		bool test_hold( std::int32_t into, std::int32_t ticks );

		// the server ticks the partner in play waited for the player this
		// level (#974); 0 without one.
		std::int32_t waited( ) const noexcept {
			return armed( ) ? m_replay.waited( ) : 0;
		}

		// pull-backs since the partner started.
		std::uint32_t pull_backs( ) const noexcept {
			return m_replay.pull_backs( );
		}

		// hard syncs (shots and uses) since the partner started.
		std::uint32_t hard_syncs( ) const noexcept {
			return m_replay.hard_syncs( );
		}

		// dropped objects put on the run's path since the partner started.
		std::uint32_t placed_drops( ) const noexcept {
			return m_replay.placed_drops( );
		}

		// the demo in play, as read: its run's start and gates (#962), for
		// the test mode's p2sr_partner_gates.
		const replay_demo_t& replay_demo( ) const noexcept {
			return m_replay.demo( );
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
		static void on_timer_start( void* context, const cm_timer_start_event_t& event );
		static void on_mode( void* context, const mode_changed_event_t& event );
		static void on_frame( void* context, const frame_event_t& event );
		static void on_portal( void* context, const portal_placed_event_t& event );
		static void on_input( void* context, const entity_input_event_t& event );
		static void on_timer_stop( void* context, const cm_timer_stop_event_t& event );

		bool         arm_map( const char* map );
		void         drop( );
		void         frame( const game_state_t& state, float frame_time );
		void         check_view( const game_state_t& state, double drawn );
		void         report_view( );
		void         fetch( );
		void         fetch_other( );
		void         take_loaded( );
		void         hold_at_gates( );
		void         read_map_gates( );
		void         cue_wait( );
		void         name_partner( );
		void         unname( );
		void         say( const char* text );
		void         say_end( const char* first );
		setting_id_t find_or_add( const setting_info_t& info );

		sources_t    m_sources{ };
		bool         m_installed{ };
		bool         m_enabled{ };
		setting_id_t m_robot_setting{ invalid_setting };
		setting_id_t m_reach_setting{ invalid_setting };
		setting_id_t m_cue_setting{ invalid_setting };
		setting_id_t m_pings_setting{ invalid_setting };
		setting_id_t m_wait_setting{ invalid_setting };
		setting_id_t m_skip_setting{ invalid_setting };
		setting_id_t m_row_setting{ invalid_setting };
		std::string  m_gates_folder;

		// the session: on from arm, a level of it started (the menu ends
		// it only then), ended by the menu.
		bool m_session{ };
		bool m_session_started{ };
		bool m_left_to_menu{ };

		// the partner in play: its map, robot and demo, and its replay.
		char                      m_map[ max_map_name ]{ };
		robot_t                   m_robot{ robot_t::orange };
		bool                      m_fetching{ };
		std::string               m_demo_path;      // the partner's demo, once there, while the other robot's comes (#954)
		std::int32_t              m_demo_ticks{ };  // the run's time
		std::int32_t              m_last_cue{ };
		bool                      m_named{ };     // the scoreboard names the partner after its runner
		bool                      m_end_said{ };  // the time it waited and its pull-backs were said this level
		Replay                    m_replay;
		bool                      m_waits{ };   // Wait for me, as the holds were set
		std::vector< map_gate_t > m_map_gates;  // the map's gate list
		const replay_hold_t*      m_cued{ };    // the hold whose wait was said

		// test mode (#931): the partner's view on the server, on the client
		// and as the server sent it, against the run's, once a tick.
		std::int32_t m_view_checked{ -1 };  // the server tick last checked
		view_check_t m_views[ 3 ]{ };
	};
}

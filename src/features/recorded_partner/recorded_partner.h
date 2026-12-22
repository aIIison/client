#pragma once

#include "callback.h"
#include "config.h"
#include "events.h"
#include "game_state.h"
#include "partner_sync.h"
#include "replay.h"
#include "view_check.h"
#include "robot.h"

#include <cstddef>
#include <cstdint>
#include <string>

// practising a coop map with a recorded partner (#775, #797): Solo Co-op on
// the map, where the other robot replays a board run's partner from its
// demo: the run chosen on the Board tab, else the WR. The partner runs the
// demo's recorded inputs (demo_files/demo_usercmds.h) through the engine's
// command source (#796), and each server tick it is placed where its run
// was, clear of the player, as p2-practice plays a partner (#1108, #1129);
// from there the game runs its command, which gives its next step, crouch,
// view, shots and uses (#1139). Where the engine can't place it, there is no partner
// (fail closed). It pings, counts
// down and taunts where its runner did (#856), unless that is turned off:
// the demo's signals (demo_files/demo_signals.h) become the partner's own
// commands as the second split-screen player. What it lets go of is put
// on the run's recorded path until it comes to rest where the run's did
// (#914): the demo's entities say what the run's partner carried
// (demo_files/demo_carried.h). All of it runs on the
// server's clock (#852): each recorded command
// carries the server's tick its client made it for, and each position the
// tick of the command before it. A guest's commands ran on the run's
// server a round trip after that tick, which its demo's packets tell (#912,
// demo_files/demo_lag.h), so they run that much later here. The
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
	// Partner timing (#1497): "adaptive" (the default) or "strict"; anything
	// else saved reads as "adaptive".
	inline constexpr const char* timing_setting{ "recorded_partner_timing" };
	// #1102: its Session settings row, which shows whether a partner plays
	// and starts or stops one; only the row's place, never read.
	inline constexpr const char* row_setting{ "tool_recorded_partner" };

	// why there is none outside challenge mode: the Practice screen and the row.
	inline constexpr const char* needs_challenge_mode{ "A recorded partner needs challenge mode" };

	// Partner timing (#1497), the Settings row and the Practice screen's:
	// Adaptive, where the partner waits where its run needed the
	// player and keeps what they still need, or Exact, where it
	// repeats its run tick for tick.
	setting_info_t timing_setting_info( ) noexcept;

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
		// holds the start of a level's run until this server tick
		// (EngineBridge::set_run_start), and whether it is still to come. optional.
		void ( *m_set_run_start )( void* context, std::int32_t tick );
		bool ( *m_run_start_waits )( void* context );
		// the client's view of a split-screen player (#931): the partner's
		// is set to the run's each frame, so its model aims where the
		// runner looked. optional.
		bool ( *m_set_view )( void* context, std::int32_t player, const vector_t& angles );
		// placement every tick (#1108), as in replay_sources_t.
		bool ( *m_place )( void* context, std::int32_t player, const vector_t& position, const vector_t& velocity );
		// test mode only: what the client has for a player's view, and the
		// eye angles the server sent for it, checked against the run.
		bool ( *m_client_view )( void* context, std::int32_t player, vector_t& angles );
		bool ( *m_sent_eye_angles )( void* context, std::int32_t player, vector_t& angles );
		// the game's root, whose maps are read for the links (read only),
		// asked at each load: the client starts before the engine is loaded.
		// optional: without it the track has no gate, press or gel links.
		std::string ( *m_game_root )( );
		// the partner's waits for the run-finished panel (#1429). optional.
		void ( *m_sync )( void* context, const partner_sync::event_t& event );
		// a line of the partner in the local chat, "<runner>: <line>", as the
		// robot's player (1 blue, 2 orange). optional.
		void ( *m_chat )( void* context, std::int32_t player, const char* text );
		// a server entity's data map field (EngineBridge::server_entity_field),
		// for the gate links' live checks. optional.
		bool ( *m_field )( void* context, std::int32_t index, const char* field, std::int64_t& value );
		// the gel under a place (EngineBridge::paint_at), for the gel
		// links' live checks. optional.
		bool ( *m_paint )( void* context, const vector_t& place, std::int32_t& power );
		// the partner's body (EngineBridge::sweep, players_collide), as in
		// replay_sources_t. optional: without the sweep the timing is Exact.
		bool ( *m_sweep )( void* context, const vector_t& from, const vector_t& to, const vector_t& mins, const vector_t& maxs, const std::int32_t* only, std::size_t count,
		                   std::int32_t skip, sweep_t& out );
		bool ( *m_players_collide )( void* context );
		// what may hurt a player (EngineBridge::set_player_damage), as in
		// replay_sources_t. optional: without it the game can kill the partner.
		bool ( *m_set_damage )( void* context, std::int32_t player, std::uint8_t mode );
		// starts a coop chamber with a partner (Client::start_partner, which
		// arms it), for a role changed in a session.
		bool ( *m_start )( void* context, const char* map );
	};

	// the replay's part of the partner's engine side, which the test mode's
	// drive (test_drive.h) plays a player with too.
	replay_sources_t replay_sources( const sources_t& sources ) noexcept;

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
		// start (its timer's, when the demo has it), of the last packet that had
		// the timer (-1 for none) and of its last command. false otherwise.
		bool run_clock( const char* map, std::int32_t& run_start, std::int32_t& timer_seen, std::int32_t& last_command ) const noexcept;

		// test mode: the partner in play stands ticks server ticks at into
		// ticks into its run, slower than its run, so the player gets ahead
		// of it (tests/game/partner_links_flings_standing.cfg). false, saying why,
		// without its demo.
		bool test_hold( std::int32_t into, std::int32_t ticks );

		// the server ticks the partner in play stood for the player this
		// level (#974); 0 without one.
		std::int32_t waited( ) const noexcept {
			return armed( ) ? m_replay.waited( ) : 0;
		}

		// the partner in play for p2sr_status: "on track", "stands (<reason>)" or "released (<reason>)";
		// "exact" in Exact, "none" without one.
		void body_status( char* text, std::size_t size ) const noexcept;

		// dropped objects put on the run's path since the partner started.
		std::uint32_t placed_drops( ) const noexcept {
			return m_replay.placed_drops( );
		}

		// the demo in play, as read: its run's start, gates (#962) and
		// links, for the test mode's p2sr_partner_gates.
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

		// an instant savestate of slot (1 to 9) was saved or loaded: the
		// partner's clock and links' states are kept with it, and put back.
		void savestate_done( bool load, std::size_t slot, bool ok );

	private:
		static void on_map_loaded( void* context, const map_loaded_event_t& event );
		static void on_level_start( void* context, const level_start_event_t& event );
		static void on_timer_start( void* context, const cm_timer_start_event_t& event );
		static void on_mode( void* context, const mode_changed_event_t& event );
		static void on_frame( void* context, const frame_event_t& event );
		static void on_portal( void* context, const portal_placed_event_t& event );
		static void on_input( void* context, const entity_input_event_t& event );
		static void on_timer_stop( void* context, const cm_timer_stop_event_t& event );

		robot_t      partner_robot( ) const noexcept;  // as set, not as played (m_robot)
		bool         arm_map( const char* map );
		void         drop( );
		void         hold_run_start( std::int32_t tick );
		void         frame( const game_state_t& state, float frame_time );
		void         check_view( const game_state_t& state, double drawn );
		void         report_view( );
		void         fetch( );
		void         fetch_other( );
		void         take_loaded( );
		void         cue_wait( std::int32_t ours );
		void         cue_stand( std::int32_t ours );
		void         sync( const partner_sync::event_t& event );
		void         chat( partner_sync::wait_t wait, bool fell );
		bool         is_exact( ) const noexcept;
		void         name_partner( );
		void         unname( );
		void         say( const char* text );
		void         say_end( const char* first );
		setting_id_t find_or_add( const setting_info_t& info );

		sources_t    m_sources{ };
		bool         m_installed{ };
		bool         m_enabled{ };
		setting_id_t m_robot_setting{ invalid_setting };
		setting_id_t m_timing_setting{ invalid_setting };
		setting_id_t m_row_setting{ invalid_setting };

		// the session: on from arm, a level of it started (the menu ends
		// it only then), ended by the menu.
		bool m_session{ };
		bool m_session_started{ };
		bool m_left_to_menu{ };

		// the partner in play: its map, robot and demo, and its replay.
		char         m_map[ max_map_name ]{ };
		robot_t      m_robot{ robot_t::orange };
		bool         m_fetching{ };
		std::string  m_demo_path;      // the partner's demo, once there, while the other robot's comes (#954)
		std::int32_t m_demo_ticks{ };  // the run's time
		bool         m_named{ };       // the scoreboard names the partner after its runner
		bool         m_end_said{ };    // the time it waited was said this level
		Replay       m_replay;
		std::int32_t m_cued{ -1 };  // the link whose wait was said
		// the partner's sync (#1429): our server tick of the run's start, the
		// link it stands at, and a savestate load not yet said.
		std::int32_t        m_run_origin{ };
		std::int32_t        m_wait_link{ -1 };
		body_reason_t       m_stand_cued{ body_reason_t::none };  // why its body stands, as said
		bool                m_fell_cued{ };                       // and whether it was said as a fall
		bool                m_rewound{ };
		partner_sync::Lines m_lines;  // said in the wait it is in
		// the clock as each savestate slot saw it, and its map.
		clock_save_t m_saved[ 9 ]{ };
		char         m_saved_map[ 9 ][ max_map_name ]{ };

		// test mode (#931): the partner's view on the server, on the client
		// and as the server sent it, against the run's, once a tick.
		std::int32_t m_view_checked{ -1 };  // the server tick last checked
		view_check_t m_views[ 3 ]{ };
	};
}

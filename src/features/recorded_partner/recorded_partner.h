#pragma once

#include "callback.h"
#include "config.h"
#include "events.h"
#include "feature.h"
#include "game_state.h"
#include "partner_sync.h"
#include "replay.h"
#include "robot.h"
#include "run_start_watch.h"
#include "view_check.h"

#include <cstddef>
#include <cstdint>
#include <string>

// practising a coop map with a recorded partner: Solo Co-op, where the other robot replays a board run's
// partner from its demo (docs/recorded_partner.md). install it, then arm( ) it for the map about to start; its
// Replay (replay.h) plays the run. it drives a player and teleports it, so it is practice only.
namespace p2sr::recorded_partner {
	// -- its settings --

	// You play: the setting stores the partner's robot, whose runner's demo it plays.
	inline constexpr const char* robot_setting{ "recorded_partner_robot" };
	// Partner timing: "adaptive" (the default) or "strict"; anything
	// else saved reads as "adaptive".
	inline constexpr const char* timing_setting{ "recorded_partner_timing" };
	// its Session settings row, which shows whether a partner plays
	// and starts or stops one; only the row's place, never read.
	inline constexpr const char* row_setting{ "tool_recorded_partner" };

	// why there is none outside challenge mode: the Practice screen and the row.
	inline constexpr const char* needs_challenge_mode{ "A recorded partner needs challenge mode" };

	// Partner timing, the Settings row and the Practice screen's: Adaptive, where the partner waits where its run
	// needed the player and keeps what they still need, or Exact, where it repeats its run tick for tick.
	setting_info_t timing_setting_info( ) noexcept;

	// the savestates its clock is kept with: the player's nine, and a takeover's lead-in.
	inline constexpr std::size_t lead_in_slot{ 10 };
	inline constexpr std::size_t saved_slots{ lead_in_slot };

	// a player in its way for this long, in server ticks, isn't just passing by.
	inline constexpr std::int32_t blocked_ticks{ 60 };

	// the split-screen player a robot is: blue the first, orange the second.
	inline std::int32_t robot_slot( robot_t robot ) noexcept {
		return robot == robot_t::blue ? 0 : 1;
	}

	// -- what it asks of the client --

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
		demo_state_t ( *m_demo )( void* context, const char* map, robot_t robot, char* path, std::size_t size,
		                          std::int32_t* ticks );

		// the engine's command source and teleport for one player (0, 1).
		bool ( *m_set_source )( void* context, std::int32_t player, command_source_fn_t source, void* source_context );
		bool ( *m_teleport )( void* context, std::int32_t player, const vector_t* position, const vector_t* angles,
		                      const vector_t* velocity );
		run_command_fn_t m_run;  // a console command
		void ( *m_toast )( void* context, const char* text );

		// the second splitscreen player's name on the coop scoreboard; null
		// gives it back. optional.
		bool ( *m_name )( void* context, const char* name );

		// one of the server's entities, and a teleport of it, for what the
		// partner drops: optional; without them a dropped object goes
		// where the inputs put it. problem says once why it can't be moved.
		entity_fn_t m_entity;
		bool ( *m_move )( void* context, std::int32_t index, const vector_t* position, const vector_t* angles,
		                  const vector_t* velocity );
		void ( *m_problem )( void* context, const char* why );
		void* m_context;

		// the ticks our challenge mode timer has counted, -1 when it isn't
		// running: the run plays where its timer had counted as
		// many. optional.
		std::int32_t ( *m_timer_ticks )( void* context );

		// holds the start of a level's run until this server tick
		// (EngineBridge::set_run_start), and whether it is still to come. optional.
		void ( *m_set_run_start )( void* context, std::int32_t tick );
		bool ( *m_run_start_waits )( void* context );

		// the client's view of a split-screen player: the partner's
		// is set to the run's each frame, so its model aims where the
		// runner looked. optional.
		bool ( *m_set_view )( void* context, std::int32_t player, const vector_t& angles );

		// placement every tick, as in replay_sources_t.
		bool ( *m_place )( void* context, std::int32_t player, const vector_t& position, const vector_t& velocity );

		// test mode only: what the client has for a player's view, and the
		// eye angles the server sent for it, checked against the run.
		bool ( *m_client_view )( void* context, std::int32_t player, vector_t& angles );
		bool ( *m_sent_eye_angles )( void* context, std::int32_t player, vector_t& angles );

		// the game's root, whose maps are read for the links (read only),
		// asked at each load: the client starts before the engine is loaded.
		// optional: without it the track has no gate, press or gel links.
		std::string ( *m_game_root )( );

		// the partner's waits for the run-finished panel. optional.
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
		bool ( *m_sweep )( void* context, const vector_t& from, const vector_t& to, const vector_t& mins,
		                   const vector_t& maxs, const std::int32_t* only, std::size_t count, std::int32_t skip,
		                   sweep_t& out );
		bool ( *m_players_collide )( void* context );

		// what a box meets but the entities listed (EngineBridge::sweep_past), as in replay_sources_t. optional: without
		// it the partner finds no way on foot.
		bool ( *m_sweep_past )( void* context, const vector_t& from, const vector_t& to, const vector_t& mins,
		                        const vector_t& maxs, const std::int32_t* past, std::size_t count, sweep_t& out );

		// what may hurt a player (EngineBridge::set_player_damage), as in
		// replay_sources_t. optional: without it the game can kill the partner.
		bool ( *m_set_damage )( void* context, std::int32_t player, std::uint8_t mode );

		// a player counts as one who jumped, as in replay_sources_t. optional: without it the partner may crouch in a jump.
		bool ( *m_set_jumped )( void* context, std::int32_t player );

		// a crouch of a player's ends, or takes longer, as in replay_sources_t. optional: without them the partner may
		// crouch where its run stood.
		bool ( *m_end_crouch )( void* context, std::int32_t player );
		bool ( *m_set_crouch_time )( void* context, std::int32_t player, std::int32_t left );

		// the partner fades out or in, as in replay_sources_t. optional: without it one that gets back to its run is
		// only teleported.
		bool ( *m_fade )( void* context, std::int32_t player, bool shown );

		// the game holds a player (EngineBridge::player_held): a full run's partner isn't placed then. optional.
		bool ( *m_held )( void* context, std::int32_t player );

		// starts a coop chamber with a partner (RecordedPartner::start, which
		// arms it), for a role changed in a session.
		bool ( *m_start )( void* context, const char* map );

		// a takeover plays the player's robot, so the partner plays the same run and keeps to it too. optional.
		bool ( *m_in_step )( void* context );
	};

	// the replay's part of the partner's engine side, which the test mode's
	// drive (test_drive.h) plays a player with too.
	replay_sources_t replay_sources( const sources_t& sources ) noexcept;

	// -- the feature --

	// on for a session, not for one map: every coop map that loads arms it for that map, until a single-player
	// map, the menu, run mode or the feature off ends it. a savestate load, a restart or the player's death needs
	// nothing of its own, but where the engine can't place the partner there is none. nothing allocates per frame.
	class RecordedPartner : public Feature< RecordedPartner > {
	public:
		RecordedPartner( );
		~RecordedPartner( ) override;

		void        install( ) override;
		void        remove( ) override;
		void        first_frame( ) override;
		std::string status( ) const override;
		void        report( Report& report ) const override;

		// off: a partner in play stops, and none starts.
		void set_enabled( bool enabled ) override;

		// adds the settings and listens to the events.
		bool install( const sources_t& sources );

		bool installed( ) const noexcept {
			return m_installed;
		}

		// its row has it on. it plays in practice mode alone, so in Run mode it isn't on( ).
		bool switched_on( ) const noexcept {
			return works( ) && value( ) != 0;
		}

		// what it asks of the client; the test drive and the takeover play a player the same way.
		sources_t client_sources( ) const;

		// switches to practice mode and starts a coop map with a partner: always in challenge mode, and in Solo Co-op
		// even when a partner is there. false when there is none to play with or the map didn't start.
		bool start( const char* map );

		// a coop map is about to start in Solo Co-op with a partner from the boards, and a session with it begins:
		// each coop map that loads next arms it for that map. false when off or the map isn't coop. the caller starts
		// the map and has switched to practice mode.
		bool arm( const char* map );

		// the session ends: the partner stops and the player's own robot
		// keeps its controls.
		void stop( );

		// -- a full run (full_run.cpp) --

		// a session whose runs are handed over level by level (partner_session/), out of challenge mode: adaptive, with
		// recoveries, and without the boards and You play. false when off or not installed.
		bool begin_full_run( robot_t partner );

		// the level that loads plays another run than the last one: its start waits until play( ) or play_without( ).
		void expect_level( const char* map );

		// the run of the expected level, taken out of demo; also with the level already started. false when there is
		// nothing to play.
		bool play( replay_demo_t& demo );

		// the expected level starts without a partner, and why is said.
		void play_without( const char* why );

		bool full_run( ) const noexcept {
			return m_full.m_on;
		}

		// it has the run of the level it is in, or of the one that loads.
		bool run_ready( ) const noexcept {
			return armed( ) && m_replay.ready( );
		}

		// the level is over for it: the game moves both robots until the next one.
		bool level_over( ) const noexcept {
			return m_full.m_over;
		}

		// the tick of its run at which it has long stood for the player to get out of its way; -1 when it doesn't.
		std::int32_t blocked_by_player( ) const noexcept {
			const bool stands = m_replay.fell( ) == body_reason_t::none && m_replay.stand( ) == body_reason_t::runner;

			return stands && m_replay.stood( ) >= blocked_ticks ? m_replay.whole_tick( ) : -1;
		}

		// it played the level's run to its last command, and stands there.
		bool run_ended( ) const noexcept {
			return m_full.m_ended;
		}

		// -- the session --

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

		// the split-screen player the partner drives: -1 while none is armed. in a full run also where it has no demo,
		// as the player keeps their robot.
		std::int32_t slot( ) const noexcept {
			return armed( ) || m_full.m_on ? robot_slot( m_robot ) : -1;
		}

		// the partner on map, its demo taken: the run's server ticks of its
		// start (its timer's, when the demo has it), of the last packet that had
		// the timer (-1 for none) and of its last command. false otherwise.
		bool run_clock( const char* map, std::int32_t& run_start, std::int32_t& timer_seen,
		                std::int32_t& last_command ) const noexcept;

		// the boards still download its run's demos.
		bool fetching( ) const noexcept {
			return m_fetching;
		}

		// how many runs were read so far: another number, another answer.
		std::uint32_t runs_read( ) const noexcept {
			return m_runs_read;
		}

		// test mode: the partner in play stands ticks server ticks at into ticks into its run, slower than its run, so
		// the player gets ahead of it (tests/game/partner_links_flings_standing.cfg). false, saying why, without its
		// demo.
		bool test_hold( std::int32_t into, std::int32_t ticks );

		// the partner may go back in its run (Replay::set_recovers): off by default, set before the level starts.
		void set_recovers( bool recovers ) noexcept {
			m_replay.set_recovers( recovers );
		}

		// test mode: the partner in play goes back to into ticks into its run and plays on from there. false, saying
		// why, when it can't.
		bool test_back( std::int32_t into );

		// its waits in the level, for the run-finished panel.
		const partner_sync::log_t& waits( ) const noexcept {
			return m_waits;
		}

		// the server ticks the partner in play stood for the player this
		// level; 0 without one.
		std::int32_t waited( ) const noexcept {
			return armed( ) ? m_replay.waited( ) : 0;
		}

		// the partner in play for p2sr_status: "on track", "stands (<reason>)", "released (<reason>)", "comes back" or
		// "comes back for the player" with "(walks)" or "(fades)", "rests (<reason>)"; "exact" in Exact, "none" without one.
		void body_status( char* text, std::size_t size ) const noexcept;

		// dropped objects put on the run's path since the partner started.
		std::uint32_t placed_drops( ) const noexcept {
			return m_replay.placed_drops( );
		}

		const Replay& replay( ) const noexcept {
			return m_replay;
		}

		// the demo in play, as read: its run's start, gates and
		// links, for the test mode's p2sr_partner_gates.
		const replay_demo_t& replay_demo( ) const noexcept {
			return m_replay.demo( );
		}

		// for the Practice screen, in partner_run.cpp: the robot the player plays (You play; the partner plays the
		// other), and how far the demo got that the partner would play on a map beside a player with that robot.
		// asking starts its download, unless the partner in play still waits for another map's.
		robot_t      player_robot( ) const noexcept;
		void         set_player_robot( robot_t robot );
		demo_state_t demo( const char* map, robot_t player ) const;

		// an instant savestate of slot (1 to 9, or a takeover's lead-in) was saved or loaded: the partner's clock and
		// links' states are kept with it, and put back.
		void savestate_done( bool load, std::size_t slot, bool worked );

	private:
		// the events.
		void on_map_loaded( const map_loaded_event_t& event );
		void on_level_start( const level_start_event_t& event );
		void on_timer_start( const cm_timer_start_event_t& event );
		void on_mode( const mode_changed_event_t& event );
		void on_frame( const frame_event_t& event );
		void on_portal( const portal_placed_event_t& event );
		void on_spawn( const player_spawn_event_t& event );
		void on_input( const entity_input_event_t& event );
		void on_timer_stop( const cm_timer_stop_event_t& event );
		void on_transition( const coop_level_transition_event_t& event );

		// recorded_partner_client.cpp: what it asks of the client.
		void         add_engine_sources( sources_t& sources ) const;
		demo_state_t board_demo( const char* map, robot_t robot, char* path, std::size_t size, std::int32_t* ticks );
		void         note_wait( const partner_sync::event_t& event );
		void         show_in_chat( std::int32_t player, const char* text );
		bool         name_player( const char* name );
		void         report_problem( const char* why );

		// set up.
		bool listen( Events& events );

		// the partner of a map, and its demo.
		robot_t partner_robot( ) const noexcept;  // as set, not as played (m_robot)
		bool    strict_timing( ) const noexcept;
		bool    arm_map( const char* map );
		void    drop( );
		void    hold_run_start( std::int32_t tick );
		void    fetch( );
		void    fetch_other( );
		void    take_loaded( );
		void    run_taken( );
		void    begin_level( std::int32_t tick );
		void    name_partner( );
		void    unname( );

		// a full run.
		void run_loads( );
		void run_level_started( const level_start_event_t& event );
		bool follows_level( const game_state_t& state );
		bool held( const game_state_t& state );
		void let_go( const char* why, std::int32_t tick );
		void watch_robot( );
		bool load_run_clock( const clock_save_t& save, bool same_map );

		// each frame.
		void frame( const game_state_t& state, float frame_time );
		bool replays_here( const game_state_t& state ) const noexcept;
		bool in_step( ) const;
		bool takeover_run_differs( ) const;
		void check_view( const game_state_t& state, double drawn );
		void report_view( );

		// what is said of it (the waits: partner_cues.cpp).
		void cue_wait( std::int32_t ours );
		void cue_stand( std::int32_t ours );
		void cue_recovery( );
		void sync( const partner_sync::event_t& event );
		void chat( partner_sync::wait_t wait, bool fell );
		void chat( partner_sync::recovery_line_t line );
		void send_line( const char* text );
		void say( const char* text );
		void say_end( const char* first );

		// its sources and settings.
		sources_t    m_sources{ };
		bool         m_installed{ };
		setting_id_t m_robot_setting{ invalid_setting };
		setting_id_t m_timing_setting{ invalid_setting };
		setting_id_t m_row_setting{ invalid_setting };

		// the session: on from arm, a level of it started (the menu ends
		// it only then), ended by the menu.
		bool m_session{ };
		bool m_session_started{ };
		bool m_left_to_menu{ };

		// the partner in play: its map, robot and demo, and its replay.
		char          m_map[ max_map_name ]{ };
		robot_t       m_robot{ robot_t::orange };
		bool          m_fetching{ };
		std::uint32_t m_runs_read{ };
		run_files_t   m_files;        // the partner's demo first, once there; then the other robot's
		bool          m_named{ };     // the scoreboard names the partner after its runner
		bool          m_end_said{ };  // the time it waited was said this level
		Replay        m_replay;

		// a full run's level: whether it is over, the tick it started at (-1 before) and the run's.
		struct full_run_t {
			bool          m_on{ };
			bool          m_over{ };
			bool          m_ended{ };  // its run did, by its last command
			bool          m_held{ };   // the game holds the partner's robot
			bool          m_died{ };   // it died after the level's end, as said
			std::int32_t  m_level_tick{ -1 };
			RunStartWatch m_start;
		};
		full_run_t m_full;

		partner_sync::log_t m_waits;

		// what it says of its waits: the link whose wait was said, our server tick of the run's start, the
		// link it stands at, and a savestate load not yet said.
		std::int32_t        m_cued{ -1 };
		std::int32_t        m_run_origin{ };
		std::int32_t        m_wait_link{ -1 };
		body_reason_t       m_stand_cued{ body_reason_t::none };  // why its body stands, as said
		bool                m_fell_cued{ };                       // and whether it was said as a fall
		bool                m_rewound{ };
		partner_sync::Lines m_lines;          // said in the wait it is in
		way_counts_t        m_way_counts{ };  // its recoveries, as said

		// the clock as each savestate slot saw it, and its map.
		clock_save_t m_saved[ saved_slots ]{ };
		char         m_saved_map[ saved_slots ][ max_map_name ]{ };

		// test mode: the partner's view on the server, on the client
		// and as the server sent it, against the run's, once a tick.
		std::int32_t m_view_checked{ -1 };  // the server tick last checked
		view_check_t m_views[ 3 ]{ };
	};
}

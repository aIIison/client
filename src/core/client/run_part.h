#pragma once

#include "boards/board_runs.h"
#include "bridge/savestate_service.h"
#include "callback.h"
#include "challenge_mode/cm_finish_screen.h"
#include "client.h"
#include "fullgame/fullgame.h"
#include "leaderboard_guard.h"
#include "practice/practice.h"
#include "run/attempts.h"
#include "run/ghost.h"
#include "run/instant_restart.h"
#include "run/restart.h"
#include "run/route_line.h"
#include "run/run_mode.h"
#include "run/timer.h"
#include "store.h"
#include "takeover/takeover.h"
#include "workshop/workshop_run.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>

namespace p2sr {

	// the run: the challenge mode and fullgame timers, what follows them, and what makes a run count.
	struct RunPart {
		explicit RunPart( Client* client ) : m_client( client ) {
		}

		// the install steps, in the order Client runs them.
		void install_attempts( );
		void install_guard( );
		void install_restart( );
		void install_instant_restart( );
		void install_ghost( );
		void install_route_line( );
		void install_takeover( );
		void follow_maps( );
		void follow_levels( );
		void install_fullgame( );
		void install_workshop( );
		void workshop_finished( const workshop::result_t& result );
		void install_run_mode( );
		void judge_runs( );
		void add_commands( );

		// a map finished loading: its trigger set is read.
		void map_loaded( const char* map );

		// a level started: the map start_map loaded gets its challenge mode switch.
		void level_started( const char* map );

		// starts an official map, in challenge mode or not, or a workshop map on this PC, "workshop/<number>/<file>".
		// false for any other map, for challenge on a map without that mode, or before the engine is up.
		bool start_map( const char* map, bool challenge );

		// a chamber in challenge mode: the menu's Continue, the CM browser's
		// Play. in Run mode the pre-run check may hold it first.
		bool play_chamber( const char* map );

		// a new attempt or run, which the pre-run check may hold first.
		enum class restart_t : std::uint8_t {
			quick,              // the Restart key's and the run-finished panel's: instant where it can be
			reload,             // the Reload level key's: the level loads
			resume_and_reload,  // the pause menu's and a workshop map's panel's: the same, once the game runs
		};

		bool request_restart( restart_t how = restart_t::quick );

		// the Restart key doesn't load the level here (run/instant_restart.h).
		bool restarts_instantly( ) const;

		// the run a recorded partner plays on a coop map, loaded or not: the one the player compares with, or the WR
		// in a takeover.
		timer::comparison_t run_to_play( const char* map );

		// what decides whether the game may upload a finish: the timer's attempt
		// and its legality, and test mode.
		cm::upload_check_t upload_check( ) const noexcept;

		// a challenge mode attempt finished: the run-finished panel opens with
		// it, unless the stock scoreboard shows.
		void finish_opened( );

		// a run's timer goes: a challenge mode attempt or a fullgame run, in either mode.
		bool timer_running( ) const noexcept;

		// run_part.cpp: what each feature gets from the client, and what its callbacks do.
		timer::timer_sources_t timer_sources( ) const;
		std::uint32_t          not_legal( timer_kind_t timer ) const;
		std::uint32_t          attempt_not_legal( ) const;
		std::uint32_t          fullgame_not_legal( ) const;

		bool may_upload( const char*& why ) const;
		void guard_failed( const char* why );

		restart::restart_sources_t restart_sources( );
		restart::reset_actions_t   reset_actions( ) const;
		bool                       load_run_save( const char* save );
		bool                       start_run_map( const char* map );

		ghost::ghost_sources_t ghost_sources( ) const;
		ghost::demo_state_t    ghost_demo( const char* map, timer::comparison_t comparison, robot_t robot, char* path,
		                                   std::size_t size );

		// the boards' answer about a run's demo, as the ghost knows it.
		static ghost::demo_state_t demo_state( boards::run_status_t status ) noexcept;

		// run_instant.cpp: what an instant restart asks of the client.
		instant_restart::sources_t instant_restart_sources( );

		std::int32_t own_player( ) const;

		bool restart_at_once( );
		bool start_kept( instant_restart::start_t start ) const;
		bool save_start( instant_restart::start_t start );
		bool load_start( instant_restart::start_t start );
		void start_done( const savestate_done_t& result );

		void on_map_loaded( const map_loaded_event_t& event );
		void on_level_start( const level_start_event_t& event );

		bool give_chapter_setup( const fullgame::chapter_setup_t& setup, const char*& why );

		void show_badge( const run_mode::badge_t& badge );

		// what development commands changed: whether any of it is on, and ends all of it, their logs too. every
		// override of theirs belongs in both.
		bool development_on( ) const;
		void end_development( );
		bool allow_development( const char* command );

		// each split's coop players, for the run-finished panel.
		using finish_players_t = std::array< timer::row_players_t, cm::max_finish_splits >;
		bool               finish_shows( ) const;
		void               split_players( finish_players_t& players );
		cm::finish_input_t finish_input( const finish_players_t& players );

		// run_takeover.cpp: the run a takeover plays, which is the WR, and what it asks of the client.
		takeover::takeover_sources_t takeover_sources( );
		takeover::robots_t           takeover_robots( ) const;
		ghost::demo_state_t          takeover_demo( const char* map, const takeover::robots_t& robots,
		                                            recorded_partner::run_files_t& files );

		ghost::demo_state_t record_demo( const char* map, recorded_partner::run_files_t& files );
		ghost::demo_state_t both_demos( const char* map, std::int32_t slot, recorded_partner::run_files_t& files );
		std::uint32_t       takeover_revision( ) const;
		void                start_run_at( std::int32_t tick );
		bool                restart_for_takeover( );
		bool                cheats_for_takeover( );
		bool                can_cover_takeover( ) const;
		bool                can_keep_lead_in( ) const;
		bool                request_lead_in( bool load );
		void                lead_in_done( const savestate_done_t& result );
		void                show_takeover_state( );

		// run_start.cpp: the steps of a start, a level start and a map load.
		bool partner_ready( ) const;
		void forget_start_map( );
		bool start_chamber( const char* map, const char* );
		bool restart_now( const char*, const char* );
		bool reload_now( const char*, const char* );
		bool resume_and_restart( const char*, const char* );
		void move_old_keys_once( );
		void open_awaited_editor( const char* map );
		void keep_challenge_mode( const char* map );
		void end_partner_session( const char* map );
		void load_triggers( const char* map );

		Client* m_client{ };

		timer::Timer           m_timer;
		attempts::SessionStats m_attempts;    // this session's attempts, for the HUD and the CM browser
		restart::Restart       m_restart;     // p2sr_restart and auto-restart
		ghost::Ghost           m_ghost;       // the ghost of the compared run; reads the timer
		route_line::RouteLine  m_route_line;  // where the compared run goes next; reads the ghost
		takeover::Takeover     m_takeover;    // plays the WR up to a point, then the player goes on

		// what is kept with the savestate of a takeover's lead-in besides the game.
		practice::Practice::instant_slot_t m_lead_in_attempt{ };

		instant_restart::InstantRestart m_instant_restart;  // the restart key's level start, kept as a savestate

		// the game's own leaderboard upload, kept from a finish that doesn't count.
		LeaderboardGuard m_leaderboard_guard;

		// the run badge, p2sr_mode and the game's settings the badge reads.
		run_mode::RunMode m_run_mode;

		fullgame::Timer m_fullgame;      // the autosplitter and load_removal rows
		std::string     m_saves_folder;  // the game's save folder, which the Full game screen reads

		workshop::WorkshopRun m_workshop;  // an attempt at a workshop map: its end, its time and its PB

		char m_start_map[ max_store_map ]{ };  // start_map's map, until its level starts
		bool m_start_challenge{ };             // and whether it is in challenge mode
	};

	// a callback that calls the run: run_callback< &RunPart::m_timer, &timer::Timer::counts >.
	template < auto... path >
	inline constexpr auto run_callback = member_callback< &Client::run, path... >;

}

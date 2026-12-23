#pragma once

#include "challenge_mode/cm_finish_screen.h"
#include "client.h"
#include "fullgame/fullgame.h"
#include "leaderboard_guard.h"
#include "run/attempts.h"
#include "run/ghost.h"
#include "run/restart.h"
#include "run/run_mode.h"
#include "run/timer.h"
#include "store.h"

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
		void install_ghost( );
		void follow_maps( );
		void follow_levels( );
		void install_fullgame( );
		void install_run_mode( );
		void judge_runs( );
		void add_commands( );

		// a map finished loading: its trigger set is read.
		void map_loaded( const char* map );
		// a level started: the map start_map loaded gets its challenge mode switch.
		void level_started( const char* map );

		// start an official map, in challenge mode or not: the menu's Continue,
		// the CM browser, a fullgame New game and chapter, and the Practice
		// screen. false for a map that isn't official (or without challenge mode,
		// for challenge), or before the engine is up.
		bool start_map( const char* map, bool challenge );
		// a chamber in challenge mode: the menu's Continue, the CM browser's
		// Play. in Run mode the pre-run check may hold it first.
		bool play_chamber( const char* map );
		// the Restart key, the pause menu's and the run-finished panel's: a new
		// attempt or run, which the pre-run check may hold first. resume: the
		// pause menu's, which lets the game run first.
		bool request_restart( bool resume = false );

		// what decides whether the game may upload a finish: the timer's attempt
		// and its legality, and test mode.
		cm::upload_check_t upload_check( ) const noexcept;
		// a challenge mode attempt finished: the run-finished panel opens with
		// it, unless the stock scoreboard shows.
		void finish_opened( );
		// a run's timer goes: a challenge mode attempt or a fullgame run, in either mode.
		bool timer_running( ) const noexcept;

		Client* m_client{ };

		timer::Timer           m_timer;
		attempts::SessionStats m_attempts;  // this session's attempts, for the HUD and the CM browser
		restart::Restart       m_restart;   // p2sr_restart and auto-restart
		ghost::Ghost           m_ghost;     // the ghost of the compared run; reads the timer
		// the game's own leaderboard upload, kept from a finish that doesn't count.
		LeaderboardGuard m_leaderboard_guard;
		// the run badge, p2sr_mode and the game's settings the badge reads.
		run_mode::RunMode m_run_mode;

		fullgame::Timer m_fullgame;      // the autosplitter and load_removal rows
		std::string     m_saves_folder;  // the game's save folder, which the Fullgame screen reads

		char m_start_map[ max_store_map ]{ };  // start_map's map, until its level starts
		bool m_start_challenge{ };             // and whether it is in challenge mode
	};

}

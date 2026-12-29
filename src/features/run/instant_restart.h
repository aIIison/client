#pragma once

#include "bridge/bridge_logic.h"
#include "bridge/savestate_service.h"
#include "callback.h"
#include "config.h"
#include "events.h"
#include "feature.h"
#include "game_state.h"
#include "run/start_moment.h"

#include <chrono>
#include <cstdint>

// instant restarts: in practice the Restart key and auto-restart load a savestate instead of the level: the player's
// arrival, kept on every load, or a chosen time before they can go, made from it (docs/practice-takeover-plan.md).
// nobody hears level_start before a start is let go, so each attempt starts as after a real load.
namespace p2sr::instant_restart {
	inline constexpr const char* lead_setting{ "instant_restart_lead" };

	// the savestates of a level's start.
	enum class start_t : std::uint8_t {
		arrival,  // as the player comes in
		landing,  // the chosen time before they can go
	};

	// what it needs of the client, all with m_context.
	struct sources_t {
		Events*             m_events;
		Config*             m_config;
		const game_state_t* m_state;
		void*               m_context;

		// switched on, in practice, with nobody online, in a game with instant savestates.
		bool ( *m_works )( void* context );

		// the savestates of the start: whether this map's is there, letting go of it, and asking for one to be made or
		// loaded. saved( ), loaded( ) or left( ) then hears how it went.
		bool ( *m_kept )( void* context, start_t start );
		void ( *m_drop )( void* context, start_t start );
		bool ( *m_save )( void* context, start_t start );
		bool ( *m_load )( void* context, start_t start );

		// the loaded level's start kept back until the player is in, or until a later tick, which the savestate waits
		// for; and the level let go (EngineBridge).
		void ( *m_hold )( void* context );
		void ( *m_hold_until )( void* context, std::int32_t tick );
		void ( *m_let_go )( void* context );

		// the level was started by itself, not from a save (EngineBridge::fresh_level).
		bool ( *m_fresh )( void* context );

		// the server tick a coop level's run is held until for a recorded partner (EngineBridge::run_start), and whether
		// it is still to start then.
		std::int32_t ( *m_run_start )( void* context );
		bool ( *m_run_waits )( void* context );

		// the split-screen player the person plays: 1 beside a recorded partner that is the first.
		std::int32_t ( *m_player )( void* context );

		// the server tick the player came in at, whether they fly through the walls, and their view and commands.
		std::int32_t ( *m_spawn_tick )( void* context );
		bool ( *m_noclip )( void* context );
		bool ( *m_view )( void* context, std::int32_t player, vector_t& angles );
		bool ( *m_set_view )( void* context, std::int32_t player, const vector_t& angles );
		bool ( *m_set_commands )( void* context, std::int32_t player, command_source_fn_t source, void* own );

		// a console command, one that fades the sound, the picture's fade after a load, the picture held on screen while
		// the game runs on, and a word to the player.
		run_command_fn_t m_run;
		run_command_fn_t m_fade_sound;
		void ( *m_fade_in )( void* context );
		void ( *m_hold_picture )( void* context, bool held );
		void ( *m_notice )( void* context, const char* text );
	};

	class InstantRestart : public Feature< InstantRestart > {
	public:
		InstantRestart( );
		~InstantRestart( ) override;

		void install( ) override;
		void remove( ) override;

		void report( Report& report ) const override;

		// adds the setting and listens to the events. false when either failed.
		bool install( const sources_t& sources );

		// the Restart key doesn't load the level where the player is now.
		bool restarts_here( ) const;

		// the same, but for the row and the game's part in it.
		bool fits_here( ) const;

		// the person's own player on the server, whoever plays the other one.
		std::int32_t own_player( ) const;

		// the Restart key or auto-restart: true when the level's start loads now. false: the level has to load, and
		// its start is kept on the way.
		bool restart( );

		// the level is on its way to its start: it counts as gone until then, so a restart would find no level.
		bool busy( ) const noexcept {
			return m_step != step_t::idle;
		}

		// the kept starts are out of date (another modpack) or of no use: their memory is free again, and the next
		// restart loads the level.
		void forget( );

		// how the savestate asked for went; why is the reason it didn't work.
		void saved( bool worked, const char* why );
		void loaded( bool worked, const char* why );

		// the player is put somewhere else (a savestate of their own, a bookmark, or their place from before the game
		// restarted): what comes after says nothing about the level's start.
		void player_placed( );

		// the level went before a savestate was made or loaded: the next one is no restart's.
		void left( );

	private:
		static constexpr std::int32_t none{ -1 };

		enum class step_t : std::uint8_t {
			idle,
			arriving,  // the level loaded; its start is held until the arrival is kept
			landing,   // held on until the player lands, and that is kept
			loading,   // a kept start is on its way
		};

		void on_map_loaded( const map_loaded_event_t& event );
		void on_level_start( const level_start_event_t& event );
		void on_level_end( const level_end_event_t& event );
		void on_frame( const frame_event_t& event );
		void on_input( const entity_input_event_t& event );
		void on_run_start( const cm_timer_start_event_t& event );
		void on_spawn( const player_spawn_event_t& event );

		// instant_restart_client.cpp: what it asks of the client.
		bool start_kept( start_t start ) const;
		bool save_start( start_t start );
		bool bring_start( start_t start );
		void start_done( const savestate_done_t& result );

		bool         can_restart( ) const;
		bool         moment_known( ) const;
		std::int32_t landing( ) const;
		bool         lands_later( ) const;
		bool         landing_kept( ) const;
		bool         arrival_kept( ) const;
		bool         load_start( );

		void print_restart( std::int32_t tick ) const;
		void watch_start( );
		void stop_watching( );

		bool making( ) const noexcept;
		void hold_player( );
		void begin_making( );
		void make( const frame_event_t& event );
		void player_arrived( );
		void arrived( );
		void make_landing( );
		void landed( bool kept );
		void drop_landing( );
		void end_making( );
		void abandon( );
		void give_up( const char* why );
		void load_level( );

		bool stand_still( std::int32_t tick, player_command_t& command ) const;

		sources_t    m_sources{ };
		setting_id_t m_lead_setting{ invalid_setting };
		bool         m_installed{ };

		char         m_map[ max_map_name ]{ };
		StartMoment  m_moment;
		std::int32_t m_run_start{ };    // the run start it was seen with
		std::int32_t m_level_start{ };  // and the server tick its level started at
		bool         m_from_start{ };   // the level began at its start, not in a save
		bool         m_refused{ };      // no start could be kept on this map

		step_t                                m_step{ step_t::idle };
		std::chrono::steady_clock::time_point m_asked{ };       // when the restart was asked for
		bool                                  m_restarting{ };  // the level that loads next is a restart's
		bool                                  m_restarted{ };   // the next level start is a restart's, from a kept start

		// the arrival: whether it was kept, the run start wanted then, and whether this map's run starts only after it.
		bool         m_has_arrival{ };
		std::int32_t m_arrival_run_start{ };
		bool         m_run_later{ };

		// the kept landing's ticks after the spawn, and which of the two is on its way.
		std::int32_t m_landing{ none };
		start_t      m_loads{ };

		// the player while a start is made.
		std::int32_t m_player{ };
		bool         m_arrived{ };
		float        m_waited{ };
		vector_t     m_angles{ };
	};
}

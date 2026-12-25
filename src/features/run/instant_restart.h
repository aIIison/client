#pragma once

#include "bridge/bridge_logic.h"
#include "callback.h"
#include "config.h"
#include "events.h"
#include "game_state.h"
#include "run/start_moment.h"

#include <chrono>
#include <cstdint>

// instant restarts: in practice the Restart key and auto-restart load a savestate of the level's untouched start, made
// at the first restart, instead of the level. the player lands a chosen time before they can go
// (docs/practice-takeover-plan.md). until then nobody hears level_start, so each attempt starts as after a real one.
namespace p2sr::instant_restart {
	inline constexpr const char* lead_setting{ "instant_restart_lead" };

	// what it needs of the client, all with m_context.
	struct sources_t {
		Events*             m_events;
		Config*             m_config;
		const game_state_t* m_state;
		void*               m_context;

		// switched on, in practice, with nobody online, in a game with instant savestates.
		bool ( *m_works )( void* context );

		// the savestate of the start: whether this map's is there, letting go of it, and asking for one to be made or
		// loaded. saved( ), loaded( ) or left( ) then hears how it went.
		bool ( *m_kept )( void* context );
		void ( *m_drop )( void* context );
		bool ( *m_save )( void* context );
		bool ( *m_load )( void* context );

		// the loaded level's start kept back, until when the savestate waits, and the level let go (EngineBridge).
		void ( *m_hold )( void* context );
		void ( *m_hold_until )( void* context, std::int32_t tick );
		void ( *m_let_go )( void* context );

		// the server tick a coop level's run is held until for a recorded partner (EngineBridge::run_start).
		std::int32_t ( *m_run_start )( void* context );

		// the split-screen player the person plays: 1 beside a recorded partner that is the first.
		std::int32_t ( *m_player )( void* context );

		// the server tick the player came in at, whether they fly through the walls, and their view and commands.
		std::int32_t ( *m_spawn_tick )( void* context );
		bool ( *m_noclip )( void* context );
		bool ( *m_view )( void* context, std::int32_t player, vector_t& angles );
		bool ( *m_set_view )( void* context, std::int32_t player, const vector_t& angles );
		bool ( *m_set_commands )( void* context, std::int32_t player, command_source_fn_t source, void* own );

		// a console command, the picture's fade after a load, and a word to the player.
		run_command_fn_t m_run;
		void ( *m_fade_in )( void* context );
		void ( *m_notice )( void* context, const char* text );
	};

	class InstantRestart {
	public:
		InstantRestart( ) = default;
		~InstantRestart( );
		InstantRestart( const InstantRestart& )            = delete;
		InstantRestart& operator=( const InstantRestart& ) = delete;

		// adds the setting and listens to the events. false when either failed.
		bool install( const sources_t& sources );
		void remove( );

		// the Restart key or auto-restart: true when the level's start loads now. false: the level has to load, and
		// its start is kept on the way.
		bool restart( );

		// a restart is on its way: the level counts as gone until it starts, so another one would find no level.
		bool busy( ) const noexcept {
			return m_step != step_t::idle;
		}

		// the kept start is out of date (another modpack) or of no use: its memory is free again, and the next restart
		// makes a new one.
		void forget( );

		// how the savestate asked for went; why is the reason it didn't work.
		void saved( bool worked, const char* why );
		void loaded( bool worked, const char* why );

		// the player is put somewhere else (a savestate of their own, a bookmark, or their place from before the game
		// restarted): what comes after says nothing about the level's start.
		void player_placed( );

		// the level went before the savestate was made or loaded: the next one is no restart's.
		void left( );

	private:
		static constexpr std::int32_t none{ -1 };

		enum class step_t : std::uint8_t {
			idle,
			making,   // the level loaded; its start is held until it is kept
			loading,  // the kept start is on its way
		};

		void on_map_loaded( const map_loaded_event_t& event );
		void on_level_start( const level_start_event_t& event );
		void on_level_end( const level_end_event_t& event );
		void on_frame( const frame_event_t& event );
		void on_input( const entity_input_event_t& event );
		void on_run_start( const cm_timer_start_event_t& event );
		void on_spawn( const player_spawn_event_t& event );

		bool         works( ) const;
		bool         moment_known( ) const;
		bool         start_kept( ) const;
		std::int32_t landing( ) const;

		void print_landing( std::int32_t tick ) const;
		void watch_start( );
		void stop_watching( );

		void begin_making( );
		void make( const frame_event_t& event );
		void player_arrived( );
		void end_making( );
		void abandon( );
		void give_up( const char* why );
		void load_level( );

		static bool stand_still( void* context, std::int32_t tick, player_command_t& command );

		sources_t    m_sources{ };
		setting_id_t m_lead_setting{ invalid_setting };
		bool         m_installed{ };

		char         m_map[ max_map_name ]{ };
		StartMoment  m_moment;
		std::int32_t m_run_start{ };   // the run start it was seen with
		bool         m_refused{ };     // no start could be kept on this map
		bool         m_restarting{ };  // the level that loads next is a restart's

		step_t                                m_step{ step_t::idle };
		std::chrono::steady_clock::time_point m_asked{ };         // when the restart was asked for
		std::int32_t                          m_landing{ none };  // the kept start's ticks after the spawn
		std::int32_t                          m_go_tick{ };       // the server tick the player can go at, after it
		bool                                  m_landed{ };        // the next level start is the kept one's

		// the start being made.
		std::int32_t m_player{ };
		bool         m_requested{ };
		bool         m_arrived{ };
		float        m_waited{ };
		vector_t     m_angles{ };
	};
}

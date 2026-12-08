#pragma once

#include "bridge_logic.h"
#include "callback.h"
#include "config.h"
#include "demos/demo_positions.h"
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
// command source (#796), and when it drifts further than the pull-back
// distance from where the demo had it, it is moved back there with the
// recorded angles and velocity; a short notice says so unless that is
// turned off. Both run on the server's clock (#852): each recorded command
// carries the server's tick its client made it for, and each position the
// tick of the command before it, and the server's tick since the level
// started is as far into the run as that, so a savestate load, a restart
// or the player's death needs nothing of its own. It drives a
// player and teleports it: practice only. Nothing allocates per frame; the
// demo is read once, on a thread of its own.
namespace p2sr::recorded_partner {
	inline constexpr const char* robot_setting{ "recorded_partner_robot" };
	inline constexpr const char* reach_setting{ "recorded_partner_reach" };
	inline constexpr const char* cue_setting{ "recorded_partner_cue" };

	// the pull-back distance's default, in units: about half a player's width
	// past where inputs alone keep it.
	inline constexpr std::int32_t default_reach{ 16 };
	// the fewest ticks between two notices of a pull-back.
	inline constexpr std::int32_t cue_ticks{ 120 };

	// ---- the timeline: the run's server clock ---------------------------------

	// the run's server tick where it starts: a demo ends with its run, so its
	// last packet's server tick less the run's final time. the first packet's
	// without a time or when the demo starts later than that; -1 without any.
	std::int32_t run_start_tick( const std::vector< demos::server_tick_t >& ticks, std::int32_t final_ticks ) noexcept;

	// the run's server tick for ours: as far into the run as the server is
	// into the level.
	std::int32_t run_tick_for( std::int32_t server_tick, std::int32_t level_start, std::int32_t run_start ) noexcept;

	// puts a demo's commands and moments on the run's server clock: a
	// command's tick becomes its tick_count, a moment's the tick of the
	// command before it, each sorted by it (the file's order among equal
	// ones). commands of another slot or without a tick_count, and moments
	// before any command, are left out.
	void to_run_clock( std::vector< demos::demo_usercmd_t >& commands, std::vector< demos::demo_moment_t >& moments );

	// the last moment at or before tick; the first before it, null without
	// any.
	const demos::demo_moment_t* moment_at( const std::vector< demos::demo_moment_t >& moments, std::int32_t tick ) noexcept;

	// the partner is further than reach from where the demo had it; with
	// reach 0 always, so it follows the recorded positions.
	bool drifted( const vector_t& position, const vector_t& recorded, std::int32_t reach ) noexcept;

	// a recorded command's inputs for the engine (the weapon stays the
	// player's own: it names an entity of the recording's game).
	void command_from( const demos::usercmd_t& recorded, player_command_t& command ) noexcept;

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
		// the boards; false when off or the map isn't coop. the caller starts
		// the map and has switched to practice mode.
		bool arm( const char* map );

		// the partner stops and the player's own robot keeps its controls.
		void stop( );

		// a partner is set up for the map (its demo may still be on its way).
		bool armed( ) const noexcept {
			return m_map[ 0 ] != '\0';
		}

		// pull-backs since the partner started.
		std::uint32_t pull_backs( ) const noexcept {
			return m_pull_backs;
		}

	private:
		static void on_map_loaded( void* context, const map_loaded_event_t& event );
		static void on_level_start( void* context, const level_start_event_t& event );
		static void on_mode( void* context, const mode_changed_event_t& event );
		static void on_frame( void* context, const frame_event_t& event );
		static bool command_for( void* context, std::int32_t tick, player_command_t& command );

		void         frame( const game_state_t& state );
		void         fetch( );
		void         take_loaded( );
		void         follow( const game_state_t& state );
		void         join_loader( );
		void         say( const char* text );
		setting_id_t find_or_add( const setting_info_t& info );

		sources_t    m_sources{ };
		bool         m_installed{ };
		bool         m_enabled{ };
		setting_id_t m_robot_setting{ invalid_setting };
		setting_id_t m_reach_setting{ invalid_setting };
		setting_id_t m_cue_setting{ invalid_setting };

		// the partner in play: its map, robot and demo, and where it stands.
		char          m_map[ 64 ]{ };
		robot_t       m_robot{ robot_t::orange };
		bool          m_fetching{ };
		bool          m_source_set{ };
		std::int32_t  m_final_ticks{ };
		std::int32_t  m_level_start{ -1 };  // the server's tick the level started on
		std::int32_t  m_run_start{ -1 };    // the run's server tick it started on
		std::int32_t  m_last_command{ };    // the run's server tick of its last command
		std::int32_t  m_last_tick{ -1 };    // the server tick last followed
		std::int32_t  m_last_cue{ };
		bool          m_ended{ };
		std::uint32_t m_pull_backs{ };

		std::vector< demos::demo_usercmd_t > m_commands;
		std::vector< demos::demo_moment_t >  m_moments;

		// the demo is read here, then taken on the game thread.
		std::thread                          m_loader;
		std::atomic< bool >                  m_loaded{ };
		bool                                 m_load_ok{ };
		std::string                          m_load_path;
		std::int32_t                         m_load_run_start{ -1 };
		std::vector< demos::demo_usercmd_t > m_load_commands;
		std::vector< demos::demo_moment_t >  m_load_moments;
	};
}

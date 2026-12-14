#pragma once

#include "demos/demo_positions.h"
#include "demos/demo_runner.h"
#include "demos/demo_values.h"
#include "events.h"
#include "game_state.h"
#include "player_model.h"
#include "robot.h"
#include "store.h"
#include "ticks.h"
#include "timer/timer.h"
#include "world_draw.h"

#include <atomic>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

// the ghost (task 3.4, #371): the local player's position and angles are
// recorded every tick of a challenge mode attempt; the PB attempt's recording
// becomes that chamber's ghost file. During later attempts the ghost races
// the run the splits compare against: the PB (the file, or the player's board
// run's demo when that is the PB), the WR or the run chosen on the Board tab,
// from its demo. It replays in step with the CM timer as the player model,
// untextured in the ghost's half-opaque accent (#806), or where the model
// can't be drawn as a flat figure with an outline; and a short trail in
// WorldDraw's ghost layer. Files live in
// <user data>/ghosts/ and are read and written on a worker; recording and
// replay run on the game thread and never allocate.
namespace p2sr::ghost {
	// ---- the recording ----------------------------------------------------------

	// one tick of the player: the tick counts from the attempt's start.
	struct sample_t {
		std::int32_t m_tick;
		vector_t     m_position;
		vector_t     m_angles;
		bool         m_ducked{ };
		bool         m_airborne{ };
	};

	// the longest attempt a ghost keeps: 30 minutes at 60 ticks a second
	// (about 3 MB a buffer). a longer attempt keeps its first 30 minutes.
	inline constexpr std::size_t max_samples{ 30 * 60 * 60 };

	// where a ghost came from.
	enum class ghost_source_t : std::uint32_t {
		attempt = 0,  // the player's own PB attempt
		demo    = 1,  // a board run, from its demo (#360, #371); never written to a file
	};

	// what a ghost file says about itself.
	struct ghost_header_t {
		ghost_source_t m_source{ ghost_source_t::attempt };
		char           m_map[ max_store_map ]{ };
		char           m_category[ max_store_category ]{ };
		float          m_interval_per_tick{ default_interval_per_tick };
		std::int32_t   m_ticks{ };  // the attempt's final time
	};

	// ---- the file format --------------------------------------------------------
	// little endian: "P2SRGHST", u32 version, u32 source, map and category as
	// fixed, zero-padded fields, f32 interval per tick, i32 final ticks, u32
	// sample count, then the samples (i32 tick, 3 f32 position, 3 f32 angles, and
	// since version 2 a u32: 1 ducked, 2 in the air).

	inline constexpr std::uint32_t format_version{ 2 };

	// the whole file as bytes.
	std::string write_ghost( const ghost_header_t& header, const sample_t* samples, std::size_t count );

	// false with the reason when the bytes aren't a ghost this build reads:
	// wrong magic, a newer version, a size that doesn't match, more samples
	// than max_samples, or ticks that go backwards.
	bool read_ghost( const std::string& bytes, ghost_header_t& header, std::vector< sample_t >& samples, std::string& error );

	// <user data>/ghosts/<category>/<map>.ghost; '/' and '\' in a map name
	// (workshop maps) become '_'. each robot has its own in coop:
	// <map>.blue.ghost and <map>.orange.ghost.
	std::string ghost_path( const char* user_data, const char* map, const char* category, robot_t robot = robot_t::none );

	// a board run's demo as ghost samples (#360): ticks from its first
	// position (a demo's view origin is the player's origin, the feet, whether
	// standing or ducked), and since a demo's
	// positions carry no view, facing the way the player moves (held while
	// standing still). samples is replaced; at most max_samples. returns the
	// sample count.
	std::size_t demo_samples( const demos::demo_position_t* positions, std::size_t count, std::vector< sample_t >& samples );

	// a coop run's demo on the run's own clock (#1132). A coop demo's own
	// ticks drift from the server's while the run plays (the game waits now
	// and then), and it ends some ticks after the finish, so counting the
	// run's time back from its end put the ghost 15 to 40 ticks ahead
	// (docs/re/ghost.md, "Where a coop run sits in its demo"). Each
	// position is placed instead at the tick after the last command before
	// its packet (demo_moment_t::m_command_tick): the packet's server tick on
	// a host, the client's tick on a guest, the ticks the player's own timer
	// counts (game_state_t::m_tick). the run starts at the tick its timer
	// did (demos::timer_start_tick: the host's demo has the timer in every
	// packet, the guest's now and then), else final_ticks before the last
	// packet's tick. -1 without either.
	std::int32_t coop_run_start( const std::vector< demos::runner_state_t >& states, const demos::demo_moment_t* moments, std::size_t count, std::int32_t final_ticks ) noexcept;
	// the moments from start on as ghost samples, as demo_samples: the
	// first is at start (a demo that starts later waits at its first).
	// returns the sample count.
	std::size_t coop_demo_samples( const demos::demo_moment_t* moments, std::size_t count, std::int32_t start, std::vector< sample_t >& samples );

	// ---- replay -----------------------------------------------------------------

	// the ghost at tick (fractional ticks interpolate). samples are sorted by
	// tick; cursor is the caller's hint from the previous call, so playing
	// forward is constant time, and a tick that jumps back or skips ahead is
	// still found. before the first sample the ghost stands at it, after the
	// last it stays at the end. false when there are no samples.
	bool sample_at( const sample_t* samples, std::size_t count, double tick, std::size_t& cursor, vector_t& position, vector_t& angles ) noexcept;

	// an angle in degrees between a and b by the shorter way round.
	float lerp_angle( float a, float b, float fraction ) noexcept;

	// ---- which run races -----------------------------------------------------------

	// the run the ghost races (#371): the one the splits compare against.
	enum class race_t : std::uint8_t {
		local_pb,      // the client's own PB attempt, from its ghost file
		board_pb,      // the player's board run while it is the PB (#360), from its demo
		world_record,  // the chamber's WR, from its demo
		board_run,     // the run chosen on the Board tab (the WR while none is), from its demo
	};

	// the run a comparison races. best segments are no single run, so they
	// race the PB, as the PB comparison does: the board run's demo when that
	// run is the PB, else the local PB's file.
	race_t race_for( timer::comparison_t comparison, bool pb_from_board ) noexcept;

	// the comparison the boards are asked about for a race's demo.
	timer::comparison_t race_comparison( race_t race ) noexcept;

	// what it is called in p2sr_status: "PB", "WR", "board run".
	const char* race_label( race_t race ) noexcept;

	// what its world label says (#875): "PB", "WR" or "Board run".
	const char* race_tag( race_t race ) noexcept;

	// its colour, 0xAARRGGBB, opaque (#875): the accent for a PB, gold for
	// the WR, mint for a run picked on the board. the figure, the trail, the
	// model's tint and the label's dot are drawn in it.
	std::uint32_t race_colour( race_t race ) noexcept;

	// how far a board run's demo got, as the boards answer.
	enum class demo_state_t : std::uint8_t {
		unknown,      // the boards don't know the run yet (or there is none)
		downloading,  // its demo is on its way
		ready,        // its demo is downloaded
		no_demo,      // the board has no demo of it
		failed,       // its demo couldn't be downloaded
	};

	// ---- the look -------------------------------------------------------------------

	// the most points of the trail behind the ghost, and how many ticks apart.
	inline constexpr std::size_t  trail_points{ 8 };
	inline constexpr std::int32_t trail_step{ 3 };

	// how see-through the ghost is from distance units away (from the
	// player's eyes to its middle): it fades out as it comes close, so it
	// never covers the view, and a little with distance. 0 to 1.
	float ghost_opacity( float distance ) noexcept;

	// how the player model stands for a ghost there (#665): faces its yaw,
	// and stands, runs, crouches or floats as the sample and its velocity
	// (units a second) say. seconds drives the animation. its colour is the
	// figure's fill: the model is drawn untextured in it (#806).
	player_pose_t ghost_pose( const sample_t& sample, const vector_t& velocity, double seconds, float opacity, race_t race = race_t::local_pb ) noexcept;

	// where between ticks the ghost is drawn (#806): clock moves on by the
	// frame's time and stays within the tick before the attempt's tick, so
	// it moves every frame rather than once a tick. a clock more than a
	// tick out (the first frame, a savestate, a seek) starts again at tick.
	double ghost_clock( double clock, std::int32_t tick, float frame_time, float interval ) noexcept;

	// into the ghost layer only, scaled by opacity, in the race's colour: a
	// trail from a position (the player's origin, at the feet) fading out
	// through the points it passed (feet, newest first),
	void draw_trail( WorldDraw& draw, const vector_t& position, const vector_t* trail, std::size_t trail_count, float opacity, race_t race = race_t::local_pb ) noexcept;
	// the ghost where the player model can't be drawn (#806): a flat,
	// half-opaque figure with an outline,
	// the size of the player standing or ducked: a body and a head, with a
	// short beam along its view,
	void draw_figure( WorldDraw& draw, const vector_t& position, const vector_t& angles, bool ducked, float opacity, race_t race = race_t::local_pb ) noexcept;
	// and its label over the head (#875): the race's tag in a pill with a dot
	// of its colour. keyed, so it fades out when it is no longer drawn (the
	// ghost came too close) and in again.
	void draw_label( WorldDraw& draw, const vector_t& position, bool ducked, race_t race ) noexcept;

	// whether the label shows at the ghost's opacity: on from label_on, off
	// below label_off again, so a ghost at the edge doesn't flicker.
	inline constexpr float label_on{ 0.7f };
	inline constexpr float label_off{ 0.5f };
	bool                   label_shown( bool shown, float opacity ) noexcept;

	// ---- the feature --------------------------------------------------------------

	struct ghost_sources_t {
		Events*             m_events;
		const timer::Timer* m_timer;  // whether a finished attempt became a PB, which run is the PB, what the splits compare against
		const char*         m_user_data;
		WorldDraw*          m_draw;  // null: recorded and replayed, never drawn (no UI)

		// the demo of the board run a comparison measures against on a map
		// (the boards' run_demo): the player's own for personal_best, the WR
		// for world_record, the chosen run for board_run. path gets the
		// downloaded file when it is ready; the first ask starts the
		// download. null: only the local PB's ghost. a coop run's demo is the
		// one of the player who was that robot.
		demo_state_t ( *m_run_demo )( void* context, const char* map, timer::comparison_t comparison, robot_t robot, char* path, std::size_t size ){ };
		// the robot the player controls; null: none, as in single player.
		robot_t ( *m_robot )( void* context ){ };
		// draws the player model in a pose, or takes it away with none (#665).
		// false when it can't: the figure is drawn. null: never.
		bool ( *m_model )( void* context, const player_pose_t* pose ){ };
		// moves when a board demo may have arrived; asked once per frame.
		std::uint32_t ( *m_board_revision )( void* context ){ };
		void* m_context{ };
	};

	class Ghost {
	public:
		Ghost( ) = default;
		~Ghost( );
		Ghost( const Ghost& )            = delete;
		Ghost& operator=( const Ghost& ) = delete;

		// allocates both buffers, starts the file worker and listens to the
		// events. false when any of that failed.
		bool install( const ghost_sources_t& sources );
		void remove( );

		// off: nothing is recorded or drawn; one branch per frame.
		void set_enabled( bool enabled ) noexcept {
			m_enabled.store( enabled, std::memory_order_relaxed );
		}

		// the p2sr_status line: the chamber's ghost and the run it is, or
		// why there is none.
		void status( char* buffer, std::size_t size ) const noexcept;

		// the run the ghost races now.
		race_t race( ) const noexcept {
			return m_race;
		}

		// for tests and the status line.
		bool has_ghost( ) const noexcept {
			return m_ghost_ready;
		}
		std::size_t ghost_samples( ) const noexcept {
			return m_ghost.size( );
		}
		std::size_t recorded_samples( ) const noexcept {
			return m_record.size( );
		}
		const ghost_header_t& ghost_header( ) const noexcept {
			return m_ghost_header;
		}
		std::uint32_t drawn( ) const noexcept {
			return m_drawn;
		}
		// where the ghost was last drawn.
		const vector_t& shown_position( ) const noexcept {
			return m_at.m_position;
		}

		// waits until the worker has nothing left to read or write, then takes
		// a finished load. tests and shutdown only.
		void flush( );

	private:
		struct job_t {
			bool                    m_write{ };
			bool                    m_demo{ };   // load: a board run's demo, not a ghost file
			race_t                  m_race{ };   // load: the run it is
			robot_t                 m_robot{ };  // load: whose run of a coop demo races
			std::string             m_path;
			ghost_header_t          m_header;
			std::vector< sample_t > m_samples;    // write: the samples; load: the result
			std::string             m_error;      // load: why it failed; empty when it read
			std::uint32_t           m_serial{ };  // load: taken only while it is still the newest
		};

		static void on_map_loaded( void* context, const map_loaded_event_t& event );
		static void on_start( void* context, const cm_timer_start_event_t& event );
		static void on_stop( void* context, const cm_timer_stop_event_t& event );
		static void on_restart( void* context, const restart_event_t& event );
		static void on_level_end( void* context, const level_end_event_t& event );
		static void on_mode_changed( void* context, const mode_changed_event_t& event );
		static void on_frame( void* context, const frame_event_t& event );

		void work( );
		void post( job_t&& job );
		void take_loaded( );
		void load_file( );
		// a coop run's demo into job's samples, or why not.
		static void read_coop_demo( job_t& job );
		// races the compared run: its demo, or the PB's file.
		void pick_ghost( );
		// the ghost goes until the newly picked run loads.
		void drop( ) noexcept;
		void frame( const game_state_t& state, float frame_time );
		void hide( ) noexcept;
		// the player became the other robot: its own ghost races.
		void set_robot( robot_t robot );

		std::atomic_bool m_enabled{ };
		ghost_sources_t  m_sources{ };
		std::string      m_user_data;
		bool             m_installed{ };

		// the attempt being recorded, reserved at install.
		std::vector< sample_t > m_record;
		bool                    m_recording{ };
		bool                    m_practice{ };       // this attempt touched practice mode
		robot_t                 m_robot{ };          // who the player controls, whose ghost races
		bool                    m_robots_mixed{ };   // this attempt controlled both (splitscreen)
		bool                    m_practice_mode{ };  // the mode right now is practice
		std::int32_t            m_start_tick{ };
		char                    m_map[ max_store_map ]{ };
		float                   m_interval{ default_interval_per_tick };

		// the chamber's ghost, replayed while an attempt runs; reserved at install.
		std::vector< sample_t > m_ghost;
		ghost_header_t          m_ghost_header{ };
		bool                    m_ghost_ready{ };
		std::size_t             m_cursor{ };
		std::uint32_t           m_drawn{ };
		bool                    m_shown{ };           // the ghost layer holds our shapes
		sample_t                m_at{ };              // the ghost as last shown
		float                   m_apart{ -1.0f };     // from the player then, feet to feet; -1 not known
		double                  m_clock{ -1.0e9 };    // the tick drawn, between ticks (ghost_clock)
		bool                    m_modelled{ };        // as the player model, not the figure
		bool                    m_labelled{ };        // its label shows (label_shown)
		char                    m_problem[ 160 ]{ };  // the last load or write failure

		// which run the ghost races, the board demo's path while it races
		// one (empty for the file's), how far that run's demo got, and the
		// revisions it was picked at.
		race_t        m_race{ race_t::local_pb };
		std::string   m_demo_path;
		demo_state_t  m_demo_state{ };
		std::uint32_t m_board_revision{ };
		std::uint32_t m_timer_revision{ };

		// the file worker: one job at a time, in order.
		std::thread                  m_worker;
		mutable std::mutex           m_mutex;
		std::condition_variable      m_wake;
		std::condition_variable      m_idle;
		std::deque< job_t >          m_jobs;
		bool                         m_busy{ };
		bool                         m_stop{ };
		job_t                        m_loaded;  // a finished load, waiting for the game thread
		std::atomic_bool             m_load_done{ };
		std::atomic< std::uint32_t > m_load_serial{ };  // the newest load asked for; a new PB bumps it too
	};
}

#pragma once

#include "boards/board_runs.h"
#include "demo_files/demo_positions.h"
#include "events.h"
#include "feature.h"
#include "game_state.h"
#include "robot.h"
#include "run/route.h"
#include "run/timer.h"
#include "store.h"
#include "ticks.h"
#include "world/player_model.h"
#include "world/world_draw.h"

#include <atomic>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

// the ghost: a challenge mode attempt is recorded every tick, and later attempts race the PB's recording, or the WR's
// or a board run's demo, as the player model or a flat figure with a short trail. files live in <user data>/ghosts/ and
// are read and written on a worker; the game thread never allocates for it.
namespace p2sr::ghost {
	// -- the recording --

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
	inline constexpr std::size_t max_samples{ 30 * 60 * static_cast< std::size_t >( ticks_per_second ) };

	// where a ghost came from.
	enum class ghost_source_t : std::uint32_t {
		attempt = 0,  // the player's own PB attempt
		demo    = 1,  // a board run, from its demo; never written to a file
	};

	// what a ghost file says about itself.
	struct ghost_header_t {
		ghost_source_t m_source{ ghost_source_t::attempt };
		char           m_map[ max_store_map ]{ };
		char           m_category[ max_store_category ]{ };
		float          m_interval_per_tick{ default_interval_per_tick };
		std::int32_t   m_ticks{ };  // the attempt's final time
	};

	// clang-format off
	// -- the file format --
	// little endian: "P2SRGHST", u32 version, u32 source, map and category as
	// fixed, zero-padded fields, f32 interval per tick, i32 final ticks, u32
	// sample count, then the samples (i32 tick, 3 f32 position, 3 f32 angles, and
	// since version 2 a u32: 1 ducked, 2 in the air).
	// clang-format on

	inline constexpr std::uint32_t format_version{ 2 };

	// the whole file as bytes.
	std::string write_ghost( const ghost_header_t& header, const sample_t* samples, std::size_t count );

	// false with the reason when the bytes aren't a ghost this build reads:
	// wrong magic, a newer version, a size that doesn't match, more samples
	// than max_samples, or ticks that go backwards.
	bool read_ghost( const std::string& bytes, ghost_header_t& header, std::vector< sample_t >& samples,
	                 std::string& error );

	// <user data>/ghosts/<category>/<map>.ghost; '/' and '\' in a map name
	// (workshop maps) become '_'. each robot has its own in coop:
	// <map>.blue.ghost and <map>.orange.ghost.
	std::string ghost_path( const char* user_data, const char* map, const char* category,
	                        robot_t robot = robot_t::none );

	// a board run's demo as ghost samples, ticks from its first position (the player's feet, standing or
	// ducked). a demo's positions carry no view, so the ghost faces the way the player moves, held while
	// standing still. samples is replaced; at most max_samples. returns the sample count.
	std::size_t demo_samples( const demos::demo_position_t* positions, std::size_t count,
	                          std::vector< sample_t >& samples );

	// -- replay --

	// the ghost at tick, interpolated between samples, which are sorted by tick. cursor is the caller's hint from the
	// previous call: playing forward is constant time, and a jump is still found. before the first sample the ghost
	// stands at it, after the last it stays at the end. false when there are no samples.
	bool sample_at( const sample_t* samples, std::size_t count, double tick, std::size_t& cursor, vector_t& position,
	                vector_t& angles ) noexcept;

	// an angle in degrees between a and b by the shorter way round.
	float lerp_angle( float a, float b, float fraction ) noexcept;

	// -- which run races --

	// the run the ghost races: the one the splits compare against.
	enum class race_t : std::uint8_t {
		local_pb,      // the client's own PB attempt, from its ghost file
		board_pb,      // the player's board run while it is the PB, from its demo
		world_record,  // the chamber's WR, from its demo
		board_run,     // the run chosen on the Board tab, from its demo; world_record while the WR stands in for it
	};

	// the run a comparison races. best segments are no single run, so they
	// race the PB, as the PB comparison does: the board run's demo when that
	// run is the PB, else the local PB's file.
	race_t race_for( timer::comparison_t comparison, bool pb_from_board ) noexcept;

	// the comparison the boards are asked about for a race's demo.
	timer::comparison_t race_comparison( race_t race ) noexcept;

	// what it is called in p2sr_status: "PB", "WR", "board run".
	const char* race_label( race_t race ) noexcept;

	// what its world label says: "PB", "WR" or "Board run".
	const char* race_tag( race_t race ) noexcept;

	// its colour, 0xAARRGGBB, opaque: the accent for a PB, gold for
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

	demo_state_t demo_state( boards::run_status_t status ) noexcept;

	// -- the look --

	// the most points of the trail behind the ghost, and how many ticks apart.
	inline constexpr std::size_t  trail_points{ 8 };
	inline constexpr std::int32_t trail_step{ 3 };

	// how see-through the ghost is from distance units away (from the
	// player's eyes to its middle): it fades out as it comes close, so it
	// never covers the view, and a little with distance. 0 to 1.
	float ghost_opacity( float distance ) noexcept;

	// how long the ghost has to be in the air, or on the ground, to be shown so: a tenth of a second.
	inline constexpr std::int32_t settled_ticks{ 6 };

	// whether the ghost is shown in the air at a sample (at is below count). a step down, or the moment on the ground
	// between two hops, doesn't make its animation flicker.
	bool in_air( const sample_t* samples, std::size_t count, std::size_t at ) noexcept;

	// how the player model stands for a ghost there: faces its yaw, and stands, runs, crouches or floats as the sample
	// and its velocity (units a second) say. seconds drives the animation. its colour is the figure's fill: the model
	// is drawn untextured in it.
	player_pose_t ghost_pose( const sample_t& sample, const vector_t& velocity, double seconds, float opacity,
	                          race_t race = race_t::local_pb ) noexcept;

	// where between ticks the ghost is drawn: clock moves on by the frame's time and stays within the tick before the
	// attempt's tick, so it moves every frame rather than once a tick. a clock more than a tick out (the first frame,
	// a savestate, a seek) starts again at tick.
	double ghost_clock( double clock, std::int32_t tick, float frame_time, float interval ) noexcept;

	// into the ghost layer only, scaled by opacity, in the race's colour: a
	// trail from a position (the player's origin, at the feet) fading out
	// through the points it passed (feet, newest first).
	void draw_trail( WorldDraw& draw, const vector_t& position, const vector_t* trail, std::size_t trail_count,
	                 float opacity, race_t race = race_t::local_pb ) noexcept;

	// the ghost where the player model can't be drawn: a flat, half-opaque figure with an outline, the
	// size of the player standing or ducked: a body and a head, with a short beam along its view.
	void draw_figure( WorldDraw& draw, const vector_t& position, const vector_t& angles, bool ducked, float opacity,
	                  race_t race = race_t::local_pb ) noexcept;

	// its label over the head: the race's tag in a pill with a dot
	// of its colour. keyed, so it fades out when it is no longer drawn (the
	// ghost came too close) and in again.
	void draw_label( WorldDraw& draw, const vector_t& position, bool ducked, race_t race ) noexcept;

	// whether the label shows at the ghost's opacity: on from label_on, off
	// below label_off again, so a ghost at the edge doesn't flicker.
	inline constexpr float label_on{ 0.7f };
	inline constexpr float label_off{ 0.5f };
	bool                   label_shown( bool shown, float opacity ) noexcept;

	// -- the feature --

	struct ghost_sources_t {
		Events* m_events;

		// whether a finished attempt became a PB, which run is the PB, what the splits compare against.
		const timer::Timer* m_timer;
		const char*         m_user_data;
		WorldDraw*          m_draw;  // null: recorded and replayed, never drawn (no UI)

		// the demo of a comparison's board run on a map (the boards' run_demo); in coop, of the player who was that
		// robot. the first ask starts the download, and path gets the file once it is here. null: only the local
		// PB's ghost.
		demo_state_t ( *m_run_demo )( void* context, const char* map, timer::comparison_t comparison, robot_t robot,
		                              char* path, std::size_t size ){ };

		// whether the WR stands in for the run chosen on a map (the boards' record_stands_in); null: never.
		bool ( *m_record_stands_in )( void* context, const char* map ){ };

		// the robot the player controls; null: none, as in single player.
		robot_t ( *m_robot )( void* context ){ };

		// draws the player model in a pose, or takes it away with none.
		// false when it can't: the figure is drawn. null: never.
		bool ( *m_model )( void* context, const player_pose_t* pose ){ };

		// moves when a board demo may have arrived; asked once per frame.
		std::uint32_t ( *m_board_revision )( void* context ){ };
		void* m_context{ };
	};

	// off: nothing is drawn, and unless the route line needs the run, nothing recorded or loaded: one branch per frame.
	class Ghost : public Feature< Ghost > {
	public:
		Ghost( );
		~Ghost( ) override;

		void        install( ) override;
		void        remove( ) override;
		void        report( Report& report ) const override;
		std::string status( ) const override;

		// allocates both buffers, starts the file worker and listens to the
		// events. false when any of that failed.
		bool install( const ghost_sources_t& sources );

		// the route line follows the same run: it is recorded and loaded with the ghost off too.
		void set_needed( bool needed ) noexcept {
			m_needed.store( needed, std::memory_order_relaxed );
		}

		// the p2sr_status line: the chamber's ghost and the run it is, or
		// why there is none.
		void status( char* buffer, std::size_t size ) const noexcept;

		// why there is no run to race.
		void why_missing( char* buffer, std::size_t size ) const noexcept;

		// the run the ghost races now.
		race_t race( ) const noexcept {
			return m_race;
		}

		// the robot the player controls, whose ghost races.
		robot_t robot( ) const noexcept {
			return m_robot;
		}

		// the way of the run the ghost races, for the route line; null while there is none.
		const route_line::route_t* route( ) const noexcept {
			return m_ghost_ready && !m_route.m_corners.empty( ) ? &m_route : nullptr;
		}

		// moves with each new route( ).
		std::uint32_t run_revision( ) const noexcept {
			return m_run_revision;
		}

		// whether the run to race is loaded.
		bool ghost_ready( ) const noexcept {
			return m_ghost_ready;
		}

		// for tests and the status line.
		std::size_t ghost_samples( ) const noexcept {
			return m_ghost.size( );
		}

		// how long the attempt has run, in ticks: the timer's time, which the splits use too. 0 outside one.
		std::int32_t attempt_ticks( const game_state_t& state ) const noexcept;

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
			bool                    m_races{ };  // write: the run races now, so its route is needed too
			race_t                  m_race{ };   // load: the run it is
			robot_t                 m_robot{ };  // load: whose run of a coop demo races
			std::string             m_path;
			ghost_header_t          m_header;
			std::vector< sample_t > m_samples;    // write: the samples; load: the result
			route_line::route_t     m_route;      // the result's way
			std::string             m_error;      // why it failed; empty when it didn't
			std::uint32_t           m_serial{ };  // the result is taken only while it is still the newest
		};

		void on_map_loaded( const map_loaded_event_t& event );
		void on_start( const cm_timer_start_event_t& event );
		void on_stop( const cm_timer_stop_event_t& event );
		void on_restart( const restart_event_t& event );
		void on_level_end( const level_end_event_t& event );
		void on_mode_changed( const mode_changed_event_t& event );
		void on_frame( const frame_event_t& event );

		// a new PB's recording: its file, and the ghost that races from now on.
		void save_recording( const ghost_header_t& header, bool races );
		void race_recording( const ghost_header_t& header );

		void work( );
		void post( job_t&& job );
		void take_loaded( );
		void take_route( ) noexcept;
		void load_file( );

		// the worker's jobs: a ghost file written or read, a board run's demo into job's samples. m_error
		// says what went wrong.
		static void save_ghost( job_t& job );
		static void load_ghost( job_t& job );
		static void read_demo( job_t& job );

		// races the compared run: its demo, or the PB's file.
		void pick_ghost( );

		// the ghost goes until the newly picked run loads.
		void drop( ) noexcept;
		void frame( const game_state_t& state, float frame_time );
		void record( const game_state_t& state, std::int32_t tick );

		// where the ghost was the last few steps back; how many of them there are.
		std::size_t find_trail( vector_t ( &trail )[ trail_points ] ) const noexcept;

		// how see-through it is there for the player (ghost_opacity); m_apart too.
		float fade( const player_state_t& player, const vector_t& position ) noexcept;
		void  hide( ) noexcept;

		// the player became the other robot: its own ghost races.
		void set_robot( robot_t robot );

		bool active( ) const noexcept {
			return on( ) || m_needed.load( std::memory_order_relaxed );
		}

		std::atomic_bool m_needed{ };  // by the route line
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
		route_line::route_t     m_route;
		std::uint32_t           m_run_revision{ };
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

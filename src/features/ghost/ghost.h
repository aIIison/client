#pragma once

#include "demos/demo_positions.h"
#include "events.h"
#include "game_state.h"
#include "store.h"
#include "ticks.h"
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

namespace p2sr::timer {
	class Timer;
}

// the PB ghost (task 3.4): the local player's position and angles are
// recorded every tick of a challenge mode attempt; the PB attempt's recording
// becomes that chamber's ghost and replays during later attempts, in step
// with the attempt's tick, as a player-sized box with a line along its view
// in WorldDraw's ghost layer. Files live in
// <user data>/ghosts/ and are read and written on a worker; recording and
// replay run on the game thread and never allocate.
namespace p2sr::ghost {
	// ---- the recording ----------------------------------------------------------

	// one tick of the player: the tick counts from the attempt's start.
	struct sample_t {
		std::int32_t m_tick;
		vector_t     m_position;
		vector_t     m_angles;
	};

	// the longest attempt a ghost keeps: 30 minutes at 60 ticks a second
	// (about 3 MB a buffer). a longer attempt keeps its first 30 minutes.
	inline constexpr std::size_t max_samples{ 30 * 60 * 60 };

	// where a ghost came from.
	enum class ghost_source_t : std::uint32_t {
		attempt = 0,  // the player's own PB attempt
		demo    = 1,  // the player's board run, from its demo (#360); never written to a file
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
	// sample count, then the samples (i32 tick, 3 f32 position, 3 f32 angles).

	inline constexpr std::uint32_t format_version{ 1 };

	// the whole file as bytes.
	std::string write_ghost( const ghost_header_t& header, const sample_t* samples, std::size_t count );

	// false with the reason when the bytes aren't a ghost this build reads:
	// wrong magic, a newer version, a size that doesn't match, more samples
	// than max_samples, or ticks that go backwards.
	bool read_ghost( const std::string& bytes, ghost_header_t& header, std::vector< sample_t >& samples, std::string& error );

	// <user data>/ghosts/<category>/<map>.ghost; '/' and '\' in a map name
	// (workshop maps) become '_'.
	std::string ghost_path( const char* user_data, const char* map, const char* category );

	// a board run's demo as ghost samples (#360): ticks from its first
	// position, feet a standing eye height under its eye, and since a demo's
	// positions carry no view, facing the way the player moves (held while
	// standing still). samples is replaced; at most max_samples. returns the
	// sample count.
	std::size_t demo_samples( const demos::demo_position_t* positions, std::size_t count, std::vector< sample_t >& samples );

	// ---- replay -----------------------------------------------------------------

	// the ghost at tick (fractional ticks interpolate). samples are sorted by
	// tick; cursor is the caller's hint from the previous call, so playing
	// forward is constant time, and a tick that jumps back or skips ahead is
	// still found. before the first sample the ghost stands at it, after the
	// last it stays at the end. false when there are no samples.
	bool sample_at( const sample_t* samples, std::size_t count, double tick, std::size_t& cursor, vector_t& position, vector_t& angles ) noexcept;

	// an angle in degrees between a and b by the shorter way round.
	float lerp_angle( float a, float b, float fraction ) noexcept;

	// ---- the feature --------------------------------------------------------------

	// the ghost's shapes at a position (the player's origin, at the feet),
	// facing angles: a box the size of the standing player and a line from
	// its eyes along the view. into the ghost layer only.
	void draw_ghost( WorldDraw& draw, const vector_t& position, const vector_t& angles ) noexcept;

	struct ghost_sources_t {
		Events*             m_events;
		const timer::Timer* m_timer;  // whether a finished attempt became a PB, and which run is the PB
		const char*         m_user_data;
		WorldDraw*          m_draw;  // null: recorded and replayed, never drawn (no UI)

		// the demo of the player's board run on a map, downloaded (the boards'
		// own_demo): when that run is the PB, the ghost races it (#360). the
		// first ask starts the download. null: only the local PB's ghost.
		bool ( *m_board_demo )( void* context, const char* map, char* path, std::size_t size ){ };
		// moves when the board demo may have arrived; asked once per frame.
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

		// the p2sr_status line: the chamber's ghost, or why there is none.
		void status( char* buffer, std::size_t size ) const noexcept;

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

		// waits until the worker has nothing left to read or write, then takes
		// a finished load. tests and shutdown only.
		void flush( );

	private:
		struct job_t {
			bool                    m_write{ };
			bool                    m_demo{ };  // load: a board run's demo, not a ghost file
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
		// races the board run's demo when it is the PB, else the file's ghost.
		void pick_ghost( );
		void frame( const game_state_t& state );
		void hide( ) noexcept;

		std::atomic_bool m_enabled{ };
		ghost_sources_t  m_sources{ };
		std::string      m_user_data;
		bool             m_installed{ };

		// the attempt being recorded, reserved at install.
		std::vector< sample_t > m_record;
		bool                    m_recording{ };
		bool                    m_practice{ };       // this attempt touched practice mode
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
		char                    m_problem[ 160 ]{ };  // the last load or write failure

		// which run the ghost is: the board demo's path while it races the
		// player's board run, empty for the file's; and the revisions it was
		// picked at.
		std::string   m_demo_path;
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

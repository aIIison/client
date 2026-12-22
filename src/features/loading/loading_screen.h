#pragma once

#include "menus/chamber_backdrop.h"
#include "events.h"
#include "progress_bar.h"
#include "menus/screen_shared.h"
#include "ui.h"

#include <atomic>
#include <cstddef>
#include <cstdint>

// the client's loading screen (#172): during every load (a map change, a
// restart, a save load, coop) it covers the screen with the map's name and
// chapter (data/game_maps.h), the load's progress, the run badge and, in a
// fullgame run, the run's time, so a load never looks like a frozen game.
// the load's start, stages and finish come from the engine through
// frontend/'s load hooks, which the client forwards here. one continuous
// screen per load (#1226): it fades in over a still of the last frame
// before the load (the UI's p2sr-open="still"), stays through the save,
// the unload, the load and the spawn, and fades into the first playable
// frame (level_start). besides the engine's own repaints it presents
// itself from the engine's progress calls, up to 60 times a second, with
// the bar moving on between the engine's stages (#312, #1240). a load that starts
// while the screen is still up carries on the same bar. while no load runs it has no listener and
// costs nothing. everything on the game thread.
namespace p2sr::loading {
	// the map file the engine names a load by: the level without folders
	// or ".bsp". false, with file empty, when level is null or empty.
	bool level_map( const char* level, char* file, std::size_t size ) noexcept;

	// what the screen says about a map.
	struct map_text_t {
		char m_name[ 48 ];   // "Smooth Jazz"; the file for a map that isn't official
		char m_where[ 64 ];  // "Chapter 1 · The Courtesy Call"; empty when it has none
	};

	// the name and chapter of an official map, else its file. an empty file
	// reads "Loading".
	void describe_map( const char* file, map_text_t& text ) noexcept;

	// the engine's percentage for a progress stage (0 to 26) of a load with
	// the server in this process (local_server) or of a client joining one:
	// the engine's two stage tables (docs/re/frontend.md). a stage the table
	// doesn't list, or a lower percentage than before, keeps previous, so
	// the bar never runs backwards.
	std::int32_t stage_percent( std::int32_t stage, bool local_server, std::int32_t previous ) noexcept;

	// the percentage of the stage after the one at percent, in the same
	// table: where the bar heads between them (#1240). 100 after the last.
	std::int32_t next_stage_percent( std::int32_t percent, bool local_server ) noexcept;

	// whether a frame ends the screen's load when no level started (the
	// first playable frame, level_start, ends it at once): after the engine
	// finished it (a load into a menu or a demo), once frames haven't been
	// loading for spawn_seconds; without a finish (a load that failed
	// early), after abandon_seconds of them. idle_seconds counts those
	// frames' time and is reset by a loading one.
	inline constexpr float spawn_seconds{ 0.5f };
	inline constexpr float abandon_seconds{ 2.0f };
	bool                   load_over( bool finished, bool loading, float frame_time, float& idle_seconds ) noexcept;

	// the bar's percentage when a load that continues another (it started
	// while the screen was still up) reached percent of its own: the rest
	// of the bar from base on, so one bar covers both.
	std::int32_t continued_percent( float base, std::int32_t percent ) noexcept;

	// how often the screen presents during a load at most: 60 a second.
	inline constexpr std::int64_t present_interval_us{ 16667 };

	// how one load went, in microseconds from its start (#312): the engine's
	// progress calls, the longest gap between two of them (the longest the
	// game thread went without calling back), and when it finished.
	struct load_timing_t {
		std::uint32_t m_updates;
		std::int64_t  m_max_update_gap_us;
		std::int64_t  m_finished_us;  // -1 while it runs
		std::int64_t  m_closed_us;    // -1 while the screen is up
	};

	class LoadingScreen {
	public:
		static constexpr const char* screen_id  = "loading";
		static constexpr const char* model_name = "loading";
		static constexpr const char* document   = "screens/loading/loading.rml";

		struct sources_t {
			Ui*     m_ui;
			Events* m_events;

			// the screen closed after a load; may be null.
			void ( *m_closed )( void* context );
			void* m_context;

			// draw and present the UI now, if a frame is due (the render
			// hook's present_ui); called on the game thread from the
			// engine's progress calls during a load. may be null: the
			// engine's own repaints are all it gets then.
			bool ( *m_present )( void* context );

			// the running fullgame run's time as the timer shows it, into
			// text; false when no fullgame run is going. read as a load
			// starts: under load removal it stands still until the load is
			// over. may be null.
			bool ( *m_run_time )( void* context, char* text, std::size_t size );

			// after a close, the bar is full and the screen stopped
			// listening: its steps (progress_bar( )) are all in. may be null.
			void ( *m_settled )( void* context );

			// how many presents (the engine's and the client's) the screen
			// has had during this load: the bar steps again only once its
			// last step was presented (progress_bar.h). may be null: it
			// steps without waiting.
			std::uint32_t ( *m_presents_seen )( void* context );
		};

		LoadingScreen( ) = default;
		~LoadingScreen( );
		LoadingScreen( const LoadingScreen& )            = delete;
		LoadingScreen& operator=( const LoadingScreen& ) = delete;

		bool install( const sources_t& sources );
		void remove( );

		// off: the next load keeps the stock loading screen.
		void set_enabled( bool enabled ) noexcept {
			m_enabled.store( enabled, std::memory_order_relaxed );
		}

		bool enabled( ) const noexcept {
			return m_enabled.load( std::memory_order_relaxed );
		}

		// a load started: true when the screen shows for it (installed and
		// on), false when the stock loading screen should.
		bool begin( const char* level, bool local_server );

		// the load reached an engine progress stage.
		void progress( std::int32_t stage );

		// the engine finished the load; the screen closes at the first
		// frame that isn't loading.
		void finish( );

		void set_badge( const run_mode::badge_t& badge );

		bool showing( ) const noexcept {
			return m_open;
		}

		// open, or closed a moment ago: the UI applies a close at a later
		// present, and the first frames after a load may not present at all,
		// so it still counts as an open screen for a while.
		bool covering( ) const noexcept {
			return m_open || m_settle_frames > 0;
		}

		// frames covering( ) stays true after the screen closes, about half
		// a second.
		static constexpr std::uint32_t settle_frames{ 30 };

		const load_timing_t& timing( ) const noexcept {
			return m_timing;
		}

		std::int32_t percent( ) const noexcept {
			return m_progress;
		}

		// the bar as shown, and its steps for the load's log.
		const ProgressBar& progress_bar( ) const noexcept {
			return m_motion;
		}

		const char* name( ) const noexcept {
			return m_text.m_name;
		}

		const char* where( ) const noexcept {
			return m_text.m_where;
		}

		const char* file( ) const noexcept {
			return m_file;
		}

		const char* run_time( ) const noexcept {
			return m_run_time;
		}

	private:
		static void on_frame( void* context, const frame_event_t& event );
		static void on_level_start( void* context, const level_start_event_t& event );

		void close( );
		void advance( std::int64_t now_us, std::uint32_t presents );
		void stop_listening( );

		std::atomic_bool m_enabled{ true };

		sources_t     m_sources{ };
		ui_model_t    m_model{ invalid_model };
		bool          m_installed{ };
		bool          m_open{ };
		bool          m_finished{ };
		bool          m_local_server{ };
		float         m_idle_seconds{ };
		std::int64_t  m_start_us{ };
		std::int64_t  m_last_update_us{ };
		std::uint32_t m_thread{ };  // the load's, the game thread
		load_timing_t m_timing{ };
		std::uint32_t m_settle_frames{ };
		bool          m_listening{ };  // to frames and level starts
		std::int32_t  m_stage{ -1 };   // the engine's last, for the log
		ProgressBar   m_motion;        // the bar between the stages

		// bound values.
		map_text_t      m_text{ };
		char            m_file[ 48 ]{ };
		char            m_run_time[ 24 ]{ };
		std::int32_t    m_engine{ };    // the engine's percentage for this load
		float           m_base{ };      // where the bar was when this load continued another
		std::int32_t    m_progress{ };  // the stage's percentage on the bar
		float           m_bar{ };       // m_motion's
		std::int32_t    m_shown{ };     // the bar, rounded, for the label
		screen_badge_t  m_badge;
		ChamberBackdrop m_backdrop;  // the loading map's picture
	};
}

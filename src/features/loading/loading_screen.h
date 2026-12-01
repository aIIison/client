#pragma once

#include "chamber_backdrop.h"
#include "events.h"
#include "ui.h"

#include <atomic>
#include <cstddef>
#include <cstdint>

// the client's loading screen (#172): during every load (a map change, a
// restart, a save load, coop) it covers the screen with the map's name and
// chapter (data/game_maps.h), the load's progress and the run badge, so a
// load never looks like a frozen game. the load's start, stages and finish
// come from the engine through frontend/'s load hooks, which the client
// forwards here. it is opaque from the first frame of the load, and
// besides the engine's own repaints it presents itself from the engine's
// progress calls, up to 60 times a second, with the bar eased between the
// engine's stages (#312). while no load runs it has no listener and costs
// nothing. everything on the game thread.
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

	// whether a frame ends the screen's load: after the engine finished it,
	// the first frame that isn't loading; without a finish (a load that
	// failed early), once frames haven't been loading for abandon_seconds.
	// idle_seconds counts those frames' time and is reset by a loading one.
	inline constexpr float abandon_seconds{ 2.0f };
	bool                   load_over( bool finished, bool loading, float frame_time, float& idle_seconds ) noexcept;

	// the bar between the engine's stages (#312): it eases from shown
	// towards target, the engine's percentage for the stage the load
	// reached, covering most of the way within ease_seconds. it never goes
	// backwards or past target, and arrives once it is within a tenth of a
	// percent. seconds is the time since the last step.
	inline constexpr float ease_seconds{ 0.3f };
	float                  ease_progress( float shown, float target, float seconds ) noexcept;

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

		void set_badge( const char* text, bool legal );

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

		const char* name( ) const noexcept {
			return m_text.m_name;
		}

		const char* where( ) const noexcept {
			return m_text.m_where;
		}

		const char* file( ) const noexcept {
			return m_file;
		}

	private:
		static void on_frame( void* context, const frame_event_t& event );

		void close( );
		void advance( std::int64_t now_us );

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
		std::int64_t  m_eased_us{ };
		std::uint32_t m_thread{ };  // the load's, the game thread
		load_timing_t m_timing{ };
		std::uint32_t m_settle_frames{ };

		// bound values.
		map_text_t      m_text{ };
		char            m_file[ 48 ]{ };
		std::int32_t    m_progress{ };  // the engine's percentage
		float           m_bar{ };       // eased towards it
		std::int32_t    m_shown{ };     // the bar, rounded, for the label
		bool            m_legal{ true };
		char            m_badge[ 40 ]{ };
		ChamberBackdrop m_backdrop;  // the loading map's picture
	};
}

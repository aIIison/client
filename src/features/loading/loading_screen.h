#pragma once

#include "events.h"
#include "feature.h"
#include "menus/chamber_backdrop.h"
#include "progress_bar.h"
#include "menus/screen_shared.h"
#include "ui.h"
#include "workshop/map_names.h"
#include "workshop/map_picture.h"

#include <atomic>
#include <cstddef>
#include <cstdint>

// the client's loading screen: the map's name and chapter, one progress bar, the run badge and a fullgame run's time.
// it fades in over a still of the last frame, presents itself from the engine's progress calls, and fades into the
// first playable frame. frontend/'s load hooks tell it about the load; idle, it costs nothing.
namespace p2sr::loading {
	// the map file the engine names a load by: the level without folders
	// or ".bsp". false, with file empty, when level is null or empty.
	bool level_map( const char* level, char* file, std::size_t size ) noexcept;

	// what the screen says about a map.
	struct map_text_t {
		char m_name[ workshop::max_shown_name ];  // "Smooth Jazz"; the file for a map that isn't official
		char m_where[ 64 ];                       // "Chapter 1 · The Courtesy Call"; empty when it has none

		// what stands under the name: a workshop map's author, or an official map's file. empty when there is nothing to add.
		char m_author[ 128 ];
		char m_file[ 48 ];
	};

	// the name and chapter of an official map, else its file. an empty file
	// reads "Loading".
	void describe_map( const char* file, map_text_t& text ) noexcept;

	// the engine's percentage for a progress stage (0 to 26) of a load with the server in this process (local_server)
	// or of a client joining one: the engine's two stage tables (docs/re/frontend.md). a stage the table doesn't list,
	// or a lower percentage than before, keeps previous, so the bar never runs backwards.
	std::int32_t stage_percent( std::int32_t stage, bool local_server, std::int32_t previous ) noexcept;

	// the percentage of the stage after the one at percent, in the same
	// table: where the bar heads between them. 100 after the last.
	std::int32_t next_stage_percent( std::int32_t percent, bool local_server ) noexcept;

	// the frames since the last one that was loading.
	struct idle_t {
		float        m_seconds;
		std::int32_t m_menu_frames;  // those in a row at the main menu
	};

	// whether a frame ends the screen's load when no level started: after the engine finished at menu_frames in the menu
	// or spawn_seconds anywhere, and without a finish (a load that failed early) at abandon_seconds.
	bool load_over( bool finished, bool loading, bool at_menu, float frame_time, idle_t& idle ) noexcept;

	// more than a level takes that follows from the menu by itself (MenuStart, or a console line that leaves the map
	// first): it loads under the same screen.
	inline constexpr std::int32_t menu_frames{ 8 };
	inline constexpr float        spawn_seconds{ 0.5f };
	inline constexpr float        abandon_seconds{ 2.0f };

	// whether a load has stood still long enough for the Leave button: leave_seconds of frames, none of which worked on
	// it. a frame of busy_frame_seconds did, since the engine loads inside a frame. waiting_seconds counts the others.
	inline constexpr float leave_seconds{ 10.0f };
	inline constexpr float busy_frame_seconds{ 0.25f };
	bool                   load_hangs( float frame_time, float& waiting_seconds ) noexcept;

	// the bar's percentage when a load that continues another (it started
	// while the screen was still up) reached percent of its own: the rest
	// of the bar from base on, so one bar covers both.
	std::int32_t continued_percent( float base, std::int32_t percent ) noexcept;

	// how often the screen presents during a load at most: 60 a second.
	inline constexpr std::int64_t present_interval_us{ step_interval_us };

	// how one load went, in microseconds from its start: the engine's
	// progress calls, the longest gap between two of them (the longest the
	// game thread went without calling back), and when it finished.
	struct load_timing_t {
		std::uint32_t m_updates;
		std::int64_t  m_max_update_gap_us;
		std::int64_t  m_finished_us;  // -1 while it runs
		std::int64_t  m_closed_us;    // -1 while the screen is up
	};

	class LoadingScreen : public Feature< LoadingScreen > {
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

			// draw and present the UI now, if a frame is due (the render hook's present_ui); called on the game thread
			// from the engine's progress calls during a load. may be null: the engine's own repaints are all it gets
			// then.
			bool ( *m_present )( void* context );

			// the running fullgame run's time as the timer shows it, into text; false when no fullgame run is going.
			// read as a load starts: under load removal it stands still until the load is over. may be null.
			bool ( *m_run_time )( void* context, char* text, std::size_t size );

			// after a close, the bar is full and the screen stopped
			// listening: its steps (progress_bar( )) are all in. may be null.
			void ( *m_settled )( void* context );

			// how many presents (the engine's and the client's) the screen has had during this load: the bar steps
			// again only once its last step was presented (progress_bar.h). may be null: it steps without waiting.
			std::uint32_t ( *m_presents_seen )( void* context );

			// the names of workshop maps, and one's picture made for the backdrop, read as its load starts; false for a
			// map without one. may be null.
			workshop::map_names_t m_names{ };
			bool ( *m_picture )( void* context, const char* level, image_t& behind ){ };

			// ends the session for the main menu: the Leave button of a coop load that hangs. null: there is none.
			void ( *m_leave )( void* context ){ };

			// the pictures shown so far, and whether one has shown since there were so many (RenderHook). null together:
			// the first frame after a close counts as one.
			std::uint32_t ( *m_pictures )( void* context ){ };
			bool ( *m_shown_since )( void* context, std::uint32_t before ){ };
		};

		LoadingScreen( );
		~LoadingScreen( ) override;

		void install( ) override;
		bool install( const sources_t& sources );
		void remove( ) override;

		void report( Report& report ) const override;

		// off: the next load keeps the stock loading screen.
		void set_enabled( bool enabled ) noexcept override {
			m_enabled.store( enabled, std::memory_order_relaxed );
		}

		bool enabled( ) const noexcept {
			return m_enabled.load( std::memory_order_relaxed );
		}

		// a load started: true when the screen shows for it (installed and
		// on), false when the stock loading screen should.
		bool begin( const char* level, bool local_server );

		// the screen is up for a map that the engine loads only later (a host swap), and no frame closes it. the bar
		// stands at percent and heads for next, which may move on with each call. that map's load takes it over. false
		// when it can't show.
		bool hold( const char* level, std::int32_t percent, std::int32_t next );

		// no map comes after all: a screen that is still held closes.
		void release( );

		// the load reached an engine progress stage.
		void progress( std::int32_t stage );

		// the engine finished the load; the screen closes at the first
		// frame that isn't loading.
		void finish( );

		void set_badge( const run_mode::badge_t& badge );

		// the Leave button shows, and Escape does the same.
		bool can_leave( ) const noexcept {
			return m_can_leave;
		}

		// both do nothing while the button doesn't show.
		void leave( );
		void key( std::int32_t key );

		bool showing( ) const noexcept {
			return m_open;
		}

		// open, or closed and still on screen: the UI applies a close in the next picture, and a level runs for up to
		// 0.3 s before its first one.
		bool covering( ) const noexcept {
			return m_open || m_closing;
		}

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

		const char* map_name( ) const noexcept {
			return m_text.m_name;
		}

		const char* where( ) const noexcept {
			return m_text.m_where;
		}

		const char* author( ) const noexcept {
			return m_text.m_author;
		}

		const char* file( ) const noexcept {
			return m_file;
		}

		const char* run_time( ) const noexcept {
			return m_run_time;
		}

		const ChamberBackdrop& backdrop( ) const noexcept {
			return m_backdrop;
		}

	private:
		// -- in the client (loading_screen_client.cpp) --

		// what the load hooks say, on the game thread. level may be null.
		void load_started( const char* level, bool local_server );
		void load_progress( std::int32_t stage );
		void load_finished( );
		void tell_coop_map( const char* level );

		// the sources' calls.
		bool run_time_text( char* text, std::size_t size ) const;
		void leave_load( );
		void load_closed( );
		void bar_settled( );

		const char* load_name( ) const noexcept {
			return m_file[ 0 ] ? m_file : "load";
		}

		// -- the screen --

		void on_frame( const frame_event_t& event );
		void on_level_start( const level_start_event_t& event );

		// the steps of begin.
		void describe_load( const char* level );
		void show_picture( const char* level );
		void start_bar( bool local_server );
		bool show( );
		void start_listening( );

		void close( );
		bool close_shown( ) const;
		void advance( std::int64_t now_us, std::uint32_t presents );
		void offer_leave( bool offered );
		void end_wait( );
		void stop_listening( );

		std::atomic_bool m_enabled{ true };
		bool             m_told_coop{ };         // the game was told that its workshop map is for two
		const char*      m_last_load{ "none" };  // whose screen the last load had

		sources_t  m_sources{ };
		ui_model_t m_model{ invalid_model };

		// where the screen is.
		bool          m_installed{ };
		bool          m_open{ };
		bool          m_held{ };             // up for a map that doesn't load yet
		bool          m_listening{ };        // to frames and level starts
		bool          m_closing{ };          // closed, but no picture has shown since
		std::uint32_t m_closing_picture{ };  // the pictures shown by then

		// the load.
		bool          m_finished{ };
		bool          m_local_server{ };
		std::uint32_t m_thread{ };    // the load's, the game thread
		std::int32_t  m_stage{ -1 };  // the engine's last, for the log
		idle_t        m_idle{ };
		std::int64_t  m_start_us{ };
		std::int64_t  m_last_update_us{ };
		load_timing_t m_timing{ };

		// the way out of a load that hangs.
		bool  m_coop{ };  // this load may wait for the other player or the server
		bool  m_can_leave{ };
		bool  m_left{ };  // the player took it
		float m_waiting_seconds{ };

		// the bar.
		std::int32_t m_engine{ };    // the engine's percentage for this load
		float        m_base{ };      // where the bar was when this load continued another
		std::int32_t m_progress{ };  // the stage's percentage on the bar
		ProgressBar  m_motion;       // the bar between the stages

		// what the document shows.
		map_text_t      m_text{ };
		char            m_file[ 48 ]{ };
		char            m_run_time[ 24 ]{ };
		float           m_bar{ };    // m_motion's
		std::int32_t    m_shown{ };  // the bar, rounded down, for the label
		screen_badge_t  m_badge;
		ChamberBackdrop m_backdrop;  // the loading map's picture

		// a workshop map's: its number, 0 for any other map, and its source, empty without one.
		std::uint64_t m_pictured_number{ };
		char          m_picture[ 48 ]{ };
	};
}

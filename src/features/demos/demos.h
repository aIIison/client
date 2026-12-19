#pragma once

#include "events.h"
#include "job_queue.h"
#include "store.h"
#include "ticks.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// automatic demos: every attempt is recorded, named predictably, indexed in
// the store, PBs kept forever and the rest pruned to a limit. A fullgame or
// chapter run's demos are one attempt, kept together in a folder of their
// own (run_folder). How a demo is
// actually recorded (the engine's record command, and where its file ends
// up) is the engine bridge's job behind DemoRecorder; this side never
// touches the game folder itself.
namespace p2sr {
	class Config;
}

namespace p2sr::demos {
	// ---- the .dem header ----------------------------------------------------------

	// every Source demo starts with this 8-byte magic.
	inline constexpr char demo_magic[ 8 ]{ 'H', 'L', '2', 'D', 'E', 'M', 'O', '\0' };

	// the fixed header every Source demo starts with (public file format).
	struct demo_header_t {
		std::int32_t m_demo_protocol;
		std::int32_t m_network_protocol;
		char         m_server[ 260 ];
		char         m_client[ 260 ];
		char         m_map[ 260 ];
		char         m_game_directory[ 260 ];
		float        m_playback_time;  // seconds
		std::int32_t m_ticks;
		std::int32_t m_frames;
		std::int32_t m_signon_length;
	};

	// the header's size on disk: "HL2DEMO\0", two ints, four 260-byte
	// strings, a float and three ints.
	inline constexpr std::size_t header_size{ 8 + 4 + 4 + 4 * 260 + 4 + 4 + 4 + 4 };

	// false when the bytes aren't a demo (wrong magic, too short, a string
	// without its terminator).
	bool parse_header( const std::uint8_t* bytes, std::size_t size, demo_header_t& header ) noexcept;
	bool read_header( const std::string& path, demo_header_t& header );

	// how many ticks a demo plays: the header's count, or its last frame's
	// tick when that is later: a demo that ended on a map change counts its
	// stop on the next map's clock (negative in sar_autorecord's fullgame
	// demos, #1475). only frames after the sign-on count: those carry the
	// clock of the level or save the recording came from (#1480). a demo that
	// pauses for good (setpause with no unpause after it, as a coop level's
	// transition ends) plays to that tick: its paused tail goes by at once
	// (#1480). 0 when the file isn't a demo. reads the whole file: once per
	// demo played.
	std::int32_t playback_ticks( const std::string& path );

	// ---- names --------------------------------------------------------------------

	// <yyyymmdd-hhmmss>_<time|reset>: when an attempt started, with the date
	// in UTC, and its time as "9-42" or "1-35-13": no ':' (not allowed on
	// Windows) and no '.', which playdemo would take as the extension
	// (#282). ticks < 0 means reset.
	std::string attempt_stamp( std::int64_t unix_time, std::int32_t ticks, float interval_per_tick = default_interval_per_tick );

	// <map>_<attempt_stamp>.dem. Demos recorded before #282 are named "9.42"
	// or "1-35.13" and still play: the playdemo line keeps the .dem.
	std::string file_name( const char* map, std::int64_t unix_time, std::int32_t ticks, float interval_per_tick = default_interval_per_tick );

	// true for a demo of an attempt that was reset (its name ends in _reset.dem).
	bool reset_demo( const char* file ) noexcept;

	// a fullgame or chapter run's demos (#394) go into one folder per
	// attempt, relative to the demos folder: fullgame/<id>/<attempt_stamp>,
	// each demo numbered in play order, <nn>_<map>.dem. category is the
	// store key "fullgame:<id>" or the bare id; anything in it but letters,
	// digits, '_' and '-' becomes '_', so it always stays one folder.
	std::string run_folder( const char* category, std::int64_t unix_time, std::int32_t ticks, float interval_per_tick = default_interval_per_tick );
	std::string run_demo_name( std::uint32_t number, const char* map );

	// the demos to delete so at most keep non-PB attempts remain: given the
	// index newest first, the files beyond the limit that aren't PBs. A
	// run's folder (what comes before the last '/' of a file) is one
	// attempt: kept or deleted whole, and kept forever when one of its
	// demos is a PB.
	std::vector< std::string > to_prune( const demo_t* demos, std::size_t count, std::size_t keep );

	// ---- recording ----------------------------------------------------------------

	// what the engine bridge provides: start and stop the game's demo
	// recording under a name, and say when the engine closed one of its
	// files. A recording goes on through a level change by itself, one file
	// per level (engine/demo_recorder_data.h): the engine closes a level's
	// file at the next level's sign-on, with continues true, and the last
	// one at the stop, synchronously inside stop( ), with continues false.
	class DemoRecorder {
	public:
		// path borrowed for the call.
		using closed_fn_t = void ( * )( void* context, const char* path, bool continues );

		virtual ~DemoRecorder( ) = default;

		virtual bool start( const char* name )                                = 0;
		virtual void stop( )                                                  = 0;
		virtual void set_closed_listener( closed_fn_t closed, void* context ) = 0;
	};

	// how many demos that aren't personal bests are kept: the "demos_keep"
	// setting (0 keeps them all), added to config when it isn't there yet.
	std::size_t keep_setting( Config& config );

	struct demos_sources_t {
		Events*       m_events;
		Store*        m_store;     // may be null: nothing is indexed
		DemoRecorder* m_recorder;  // may be null: nothing is recorded
		std::string   m_folder;    // <user data>/demos
		std::size_t   m_keep;      // non-PB attempts to keep (a run's folder is one); 0 keeps everything

		// wall clock for names and the index; null uses the system clock.
		std::int64_t ( *m_unix_time )( );

		// the finished attempt counts (the timer's counts( )): one that
		// doesn't is never indexed as a PB demo (#326). null: every one counts.
		bool ( *m_counts )( void* context ){ };
		void* m_context{ };
	};

	class Demos {
	public:
		Demos( ) = default;
		~Demos( );
		Demos( const Demos& )            = delete;
		Demos& operator=( const Demos& ) = delete;

		bool install( const demos_sources_t& sources );
		void remove( );

		bool recording( ) const noexcept {
			return m_recording;
		}

		// off: no new recording starts; one that runs finishes as usual.
		void set_enabled( bool enabled ) noexcept {
			m_enabled = enabled;
		}

		// waits until the worker finished every move and deletion so far.
		void flush( ) {
			m_files.flush( );
		}

		// the worker: the demo stamps append a recording's signature here
		// before Demos moves the file (#1018).
		JobQueue& files( ) noexcept {
			return m_files;
		}

		// deletes one demo of the index (file as the index names it, relative
		// to the demos folder): its index row now, its file on the worker.
		// false before install or for a name that isn't a file in that folder.
		bool delete_demo( const char* file );

		// the demo of the attempt finished in this map: a finished attempt's
		// recording stops at the game's finish (cm_timer_stop) and moves
		// into the demos folder under its final name, so the run-finished
		// panel's Watch demo (#326, #350) plays it at once. its path, or
		// empty when no finished attempt was recorded since the map (or the
		// attempt) started. leaving the map keeps it, so Watch demo plays it
		// from the menu (#426). the move runs on the worker: flush( ) before
		// opening the file.
		const std::string& finished_demo( ) const noexcept {
			return m_finished;
		}

		// a fullgame or chapter run is going: its demos go into its folder.
		bool in_run( ) const noexcept {
			return m_run;
		}

	private:
		void begin_recording( );
		void stop_recording( std::int32_t ticks = -1 );
		void file_attempt( const std::string& source, std::int32_t ticks );
		void file_run_demo( const std::string& source );
		void end_run( std::int32_t ticks, bool finished );
		void index_and_prune( const demo_t* fresh, std::size_t count );

		static void on_closed( void* context, const char* path, bool continues );

		static void on_frame( void* context, const frame_event_t& event );
		static void on_level_start( void* context, const level_start_event_t& event );
		static void on_timer_stop( void* context, const cm_timer_stop_event_t& event );
		static void on_restart( void* context, const restart_event_t& event );
		static void on_level_end( void* context, const level_end_event_t& event );
		static void on_mode( void* context, const mode_changed_event_t& event );
		static void on_run_start( void* context, const timer_start_event_t& event );
		static void on_run_finish( void* context, const timer_finish_event_t& event );
		static void on_run_reset( void* context, const timer_reset_event_t& event );

		demos_sources_t m_sources{ };
		bool            m_enabled{ true };
		bool            m_recording{ };
		bool            m_other_recording{ };  // another tool (SAR) records already
		bool            m_in_level{ };         // between level_start and level_end
		std::string     m_name;                // what the recorder records under
		std::int32_t    m_end_ticks{ -1 };     // the attempt's time while stop_recording stops it; -1: a reset
		std::uint32_t   m_take{ };             // attempts recorded, for m_name
		std::string     m_map;
		std::int64_t    m_started_at{ };
		std::string     m_finished;  // finished_demo( )
		std::int32_t    m_previous_pb{ no_time };
		float           m_interval{ default_interval_per_tick };
		bool            m_practice_mode{ };  // the client is in practice mode

		// the fullgame or chapter run going (#394): the recording that runs
		// when it starts, and every one after it until it ends, is its own.
		// it goes on through the run's loads (#1380), and each of its files
		// (one per level) moves into the run's folder as the engine closes
		// it, under the folder's working name (its start stamp alone); the
		// run's end renames the folder with the time and indexes its demos.
		bool                  m_run{ };
		bool                  m_run_recording{ };  // the current recording is the run's
		std::string           m_run_category;      // the store key, "fullgame:<id>"
		std::int64_t          m_run_started_at{ };
		std::int32_t          m_run_previous_pb{ no_time };
		bool                  m_run_practice{ };  // the run touched practice mode: never a PB
		std::vector< demo_t > m_run_demos;        // filed so far; m_file is the name inside the folder

		// file moves and deletions run here, never on the game thread.
		JobQueue m_files;
	};
}

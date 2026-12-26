#pragma once

#include "callback.h"
#include "config.h"
#include "demo_folder.h"
#include "events.h"
#include "job_queue.h"
#include "store.h"
#include "ticks.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// automatic demos: every attempt is recorded, named predictably, indexed in the store, PBs kept forever and the
// rest pruned to a limit. Demos::install( ) starts it. How a demo is actually recorded is the engine bridge's job
// behind DemoRecorder; this side never touches the game folder itself.
namespace p2sr::demos {
	// -- the .dem header (demo_header.cpp) --

	// every Source demo starts with this 8-byte magic.
	inline constexpr char demo_magic[ 8 ]{ 'H', 'L', '2', 'D', 'E', 'M', 'O', '\0' };

	// the largest demo the client downloads; no run has one like it.
	inline constexpr std::size_t max_demo_size{ 64 * 1024 * 1024 };

	// a demo's whole file into bytes; false, with bytes empty, when it can't be read or is larger than that.
	bool read_demo( const std::string& path, std::string& bytes );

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

	// the header's size on disk: "HL2DEMO\0", two ints, four 260-byte strings, a float and three ints.
	inline constexpr std::size_t header_size{ 8 + 4 + 4 + 4 * 260 + 4 + 4 + 4 + 4 };

	// false when the bytes aren't a demo (wrong magic, too short, a string without its terminator).
	bool parse_header( const std::uint8_t* bytes, std::size_t size, demo_header_t& header ) noexcept;
	bool read_header( const std::string& path, demo_header_t& header );

	// how many ticks a demo plays: the header's count, or its last frame's tick when that is later. a demo that
	// pauses for good (as a coop level's transition ends) plays to that tick: its paused tail goes by at once.
	// 0 when the file isn't a demo. reads the whole file: once per demo played.
	std::int32_t playback_ticks( const std::string& path );

	// -- names (demo_index.cpp) --

	// <yyyymmdd-hhmmss>_<time|reset>: when an attempt started, with the date in UTC, and its time as "9-42" or
	// "1-35-13": no ':' (not allowed on Windows) and no '.', which playdemo would take as the extension.
	// ticks < 0 means reset.
	std::string attempt_stamp( std::int64_t unix_time, std::int32_t ticks,
	                           float interval_per_tick = default_interval_per_tick );

	// <map>_<attempt_stamp>.dem. <map> is the map's file without a workshop map's folders, cut to fit the index and
	// max_demo_name, with '_' for what the game can't open a demo by. older demos are named "9.42" or "1-35.13" and
	// still play: the playdemo line keeps the .dem.
	std::string file_name( const char* map, std::int64_t unix_time, std::int32_t ticks,
	                       float interval_per_tick = default_interval_per_tick );

	// the demo of a workshop map's attempt that went on from a save, as after a death: it has the whole attempt's time, but
	// shows only the part after the last load. its name says so: <map>_last-part_<attempt_stamp>.dem.
	inline constexpr char last_part_mark[]{ "_last-part" };

	std::string last_part_name( const char* map, std::int64_t unix_time, std::int32_t ticks,
	                            float interval_per_tick = default_interval_per_tick );

	// true for a file named like that, wherever in its name it is said.
	bool last_part( const char* file ) noexcept;

	// what a file is called while the game records it: p2sr_<map>_<take>, <map> as in file_name.
	inline constexpr const char* recording_prefix{ "p2sr_" };

	std::string recording_name( const char* map, std::uint32_t take );

	// a fullgame or chapter run's demos go into one folder per attempt, relative to the demos folder:
	// fullgame/<id>/<attempt_stamp>. category is the store key "fullgame:<id>" or the bare id; anything in it but
	// letters, digits, '_' and '-' becomes '_', so it always stays one folder.
	std::string run_folder( const char* category, std::int64_t unix_time, std::int32_t ticks,
	                        float interval_per_tick = default_interval_per_tick );

	// the store key again, from a demo in such a folder. what became '_' stays one: no id has any other character.
	std::string run_category( const std::string& file );

	// each demo in there is numbered in play order: <nn>_<map>.dem, <map> as in file_name.
	std::string run_demo_name( std::uint32_t number, const char* map );

	// when a name is taken, a number that sorts behind it follows the stamp: <stamp>_2.
	struct name_stamp_t {
		std::int64_t m_started_at;
		std::int32_t m_ticks;  // -1: a reset
		std::size_t  m_mark;   // where the time or "reset" is in the name, and how long
		std::size_t  m_mark_length;
	};

	// the stamp a demo's name (without ".dem") or a run's folder ends with. false for one without.
	bool read_stamp( const std::string& name, name_stamp_t& stamp );

	// a reset run's folder with its time in place of "reset", its number kept.
	std::string timed_folder( const std::string& folder, std::int32_t ticks, float interval_per_tick );

	// -- what the index says (demo_index.cpp) --

	// true for a demo of an attempt that was reset: it has no time, whatever its file is called.
	bool reset_demo( const demo_t& demo ) noexcept;

	// true for one of a fullgame or chapter run's demos; file as the index names it.
	bool run_demo( const char* file ) noexcept;

	// what a demo is counted and deleted with: its own file's name, or one that all demos of its run have in common. that
	// is no folder's: some of a finished run's may still be in the folder of a reset one.
	std::string attempt_of( const char* file );

	// every demo in the index, newest first; with a map only that map's.
	std::vector< demo_t > stored_demos( const Store& store, const char* map = nullptr );

	// true when one of the demos has that file, as the index names it.
	bool holds( const std::vector< demo_t >& demos, const char* file ) noexcept;

	// the demo of a chamber's PB as it stands, however many came after it; a run's demos are no chamber's. false when that
	// PB has none, even if an older one does.
	bool find_pb_demo( const Store& store, const char* map, demo_t& pb );

	// the demos to delete so at most keep non-PB attempts remain: given the index newest first, the files beyond the
	// limit that aren't PBs. a run's folder is one attempt: kept or deleted whole, and kept forever when one of its
	// demos is a PB.
	std::vector< std::string > to_prune( const demo_t* demos, std::size_t count, std::size_t keep );

	// how many demos that aren't personal bests are kept: the "demos_keep" setting (0 keeps them all), added to
	// config when it isn't there yet.
	std::size_t keep_setting( Config& config );

	// -- recording (demos.cpp) --

	// what the engine bridge provides: start and stop the game's demo recording under a name, and say when the
	// engine closed one of its files.
	class DemoRecorder {
	public:
		// a recording goes on through a level change by itself, one file per level (engine/demo_recorder_data.h):
		// the engine closes a level's file at the next level's sign-on, with continues true, and the last one at the
		// stop, synchronously inside stop( ), with continues false. path borrowed for the call.
		struct recording_listener_t {
			void ( *m_closed )( void* context, const char* path, bool continues ){ };

			// a level's file is open, and has what the stamps held for it.
			void ( *m_opened )( void* context ){ };

			// the recording is over without a file to keep: a savestate load went back to before it, and path is the
			// file it left without an end. path is empty when none was open: the engine couldn't open one, or it stopped
			// before the first or between two levels.
			void ( *m_undone )( void* context, const char* path ){ };

			// a load went back to a recording of ours that was stopped since. true lets it go on.
			bool ( *m_brought_back )( void* context ){ };

			void* m_context{ };
		};

		virtual ~DemoRecorder( ) = default;

		virtual bool start( const char* name )                                      = 0;
		virtual void stop( )                                                        = 0;
		virtual void set_recording_listener( const recording_listener_t& listener ) = 0;
	};

	struct demos_sources_t {
		Events*       m_events;
		Store*        m_store;     // may be null: nothing is indexed
		DemoRecorder* m_recorder;  // may be null: nothing is recorded
		std::string   m_folder;    // <user data>/demos
		std::size_t   m_keep;      // non-PB attempts to keep (a run is one); 0 keeps everything. set_keep( ) changes it

		// wall clock for names and the index; null uses the system clock.
		std::int64_t ( *m_unix_time )( );

		// the finished attempt counts (the timer's counts( )), and the finished run (the fullgame timer's): one that
		// doesn't is never indexed as a PB demo. null: every one counts.
		bool ( *m_counts )( void* context ){ };
		bool ( *m_run_counts )( void* context ){ };

		// the map that runs belongs to the run going. null: every one does.
		bool ( *m_run_map )( void* context, const char* map ){ };
		void* m_context{ };

		// a line for the console, printed from the worker too. may be null.
		print_fn_t m_print{ };

		// a line for the player, on the game thread. may be null.
		void ( *m_notice )( void* context, const char* text ){ };
	};

	class Demos {
	public:
		Demos( ) = default;
		~Demos( );
		Demos( const Demos& )            = delete;
		Demos& operator=( const Demos& ) = delete;

		bool install( const demos_sources_t& sources );
		void remove( );

		// off: no new recording starts; one that runs finishes as usual.
		void set_enabled( bool enabled ) noexcept {
			m_enabled = enabled;
		}

		// how many non-PB attempts to keep, from the next demo on: changing it deletes nothing.
		void set_keep( std::size_t keep ) noexcept {
			m_sources.m_keep = keep;
		}

		// takes that number from the "demos_keep" setting, now and at every change until remove( ). false when config
		// has no room for the listener: then it is only taken now.
		bool follow_keep( Config& config );

		// deletes a demo of the index (file as the index names it), a run's with all the others of the run: their files,
		// their rows and the run's folder. nothing the index doesn't name is touched. at once, so the player gets a
		// true answer: false for a name the index doesn't have, or when a file couldn't go, which keeps its row.
		bool delete_demo( const char* file );

		// the demo of the attempt finished in this map, for the run-finished panel's Watch demo: its path, or empty
		// when none was recorded since the map (or the attempt) started. leaving the map keeps it. the worker moves the
		// file there and may have to give it another name, or none: flush( ) before asking for one to open.
		const std::string& finished_demo( ) const noexcept {
			return m_finished;
		}

		// one of ours runs, from its start on. it is over when the engine can't open its file a few ticks later.
		bool recording( ) const noexcept {
			return m_recording;
		}

		// the recording that runs ends, as a reset attempt unless ticks says it finished.
		void stop_recording( std::int32_t ticks = -1 );

		// a workshop map's attempt finished: its demo ends here, with the attempt's time. pb: it is the new one. last_part:
		// the attempt went on from a save, so its demo doesn't show all of it.
		void finish_workshop( std::int32_t ticks, bool pb, bool last_part );

		// a fullgame or chapter run is going: its demos go into its folder.
		bool in_run( ) const noexcept {
			return m_run;
		}

		// waits until the worker finished every move and deletion so far, and tells the index what came of them.
		void flush( );

		// the worker: the demo stamps append a recording's signature here before Demos moves the file.
		JobQueue& files( ) noexcept {
			return m_files;
		}

	private:
		// how the attempt that is recorded ended, while its recording stops.
		struct attempt_end_t {
			std::int32_t m_ticks{ -1 };  // -1: a reset
			bool         m_pb{ };
			bool         m_last_part{ };
		};

		// a recording from its start to its files.
		void begin_recording( );
		void file_opened( );
		void file_closed( const char* path, bool continues );
		void recording_undone( const char* path );
		bool recording_brought_back( );
		void file_attempt( const std::string& source );
		void end_recording( );
		void file_run_demo( const std::string& source );

		// a run. ticks < 0: it was reset.
		bool records_run( ) const;
		void end_run( std::int32_t ticks );
		void reset_run( );
		bool end_with_next_file( std::int32_t ticks );

		// the index.
		std::int32_t pb_ticks( const char* map, const char* category ) const;
		std::int32_t workshop_pb_ticks( const char* map ) const;
		void         read_folder( );
		void         prune( const demo_t& fresh );
		void         update_index( );
		void         mark_pbs( std::vector< demo_t >& found ) const;

		// the game's events, and the setting's change.
		void on_frame( const frame_event_t& event );
		void on_level_start( const level_start_event_t& event );
		void on_timer_stop( const cm_timer_stop_event_t& event );
		void on_restart( const restart_event_t& event );
		void on_level_end( const level_end_event_t& event );
		void on_run_start( const timer_start_event_t& event );
		void on_run_finish( const timer_finish_event_t& event );
		void on_run_reset( const timer_reset_event_t& event );
		void on_setting( setting_id_t setting );

		demos_sources_t m_sources{ };
		Config*         m_config{ };  // follow_keep( )'s
		bool            m_enabled{ true };

		// what the game does.
		bool        m_in_level{ };         // between level_start and level_end
		bool        m_other_recording{ };  // another tool (SAR) records already
		float       m_interval{ default_interval_per_tick };
		std::string m_map;

		// the recording that runs.
		bool          m_recording{ };
		std::string   m_name;     // what the recorder records under
		std::uint32_t m_take{ };  // attempts recorded, for m_name
		attempt_end_t m_end;
		std::int64_t  m_started_at{ };
		std::int32_t  m_previous_pb{ no_time };
		std::string   m_finished;  // finished_demo( )

		// the fullgame or chapter run going: the recording that runs when it starts is its own, and so is every one
		// after it in a map of the run, until it ends. a map in between that isn't the run's has an attempt of its own.
		bool          m_run{ };
		bool          m_run_recording{ };  // the current recording is the run's
		std::string   m_run_category;      // the store key, "fullgame:<id>"
		std::int64_t  m_run_started_at{ };
		std::int32_t  m_run_previous_pb{ no_time };
		std::uint32_t m_run_files{ };  // recorded so far

		// its recording is between two levels' files, and the run ended there: it is over with the next file, which gets
		// the end the stamps hold.
		bool         m_between_files{ };
		bool         m_run_ends{ };
		std::int32_t m_run_end_ticks{ };

		// the demos folder. what it moves and deletes runs on the worker, never on the game thread.
		DemoFolder m_demo_folder;
		JobQueue   m_files;
	};
}

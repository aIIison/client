#pragma once

#include "blake3.h"
#include "events.h"
#include "feature_table.h"
#include "job_queue.h"
#include "plugin_data_host.h"
#include "run/run_mode.h"
#include "setting_stamps.h"
#include "stamp_format.h"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <map>
#include <mutex>
#include <string>
#include <vector>

// the client's demo data: every demo the game records, the
// client's or not, carries what a verifier needs, in the moderators'
// Plugin Demo Data format (stamp_format.h). At the start of each demo file
// (a recording that goes through level changes has one per level) the
// client writes the loaded-plugin record, itself and its binaries'
// checksum, run or practice mode, the run status and badge, every feature
// row, test mode, the console variables, the client settings outside the
// console, the mounted modpacks, the game files that matter for runs, and
// then each change; the timer's events with wall-clock times and
// pauses as they come. The record is written again whenever a library
// loads, unloads or registers a name. Native mods write their own data
// through it (PluginDataHost). Once the engine closed a file, its signature
// block is appended on the demo files' worker. Nothing is written while
// the demo doesn't take data (between a level's SIGNONSTATE_NEW and
// SIGNONSTATE_FULL): it waits and goes in once it does. Writes happen at a
// file's start, on changes and at its end, never as a matter of course per
// frame; files are hashed on a worker.
namespace p2sr::demos {
	// how the stamps reach the recording: the engine's recorder data
	// (engine/demo_recorder_data.h) behind EngineDemoRecorder.
	class StampSink {
	public:
		using variable_fn_t = void ( * )( void* context, const char* name, const char* value );

		// a demo file takes data now; a demo file closed (its full path),
		// with whether the recording goes on into another.
		struct file_listener_t {
			void ( *m_ready )( void* context ){ };
			void ( *m_closed )( void* context, const char* path, bool continues ){ };
			void* m_context{ };
		};

		virtual ~StampSink( ) = default;

		// custom data can be written now; write( ) is one message.
		virtual bool ready( )                                    = 0;
		virtual bool write( const void* data, std::size_t size ) = 0;
		// the variables a demo records that aren't at their defaults, and
		// from set_variable_listener on, each change of one (null stops).
		virtual void visit_variables( variable_fn_t visit, void* context )          = 0;
		virtual void set_variable_listener( variable_fn_t listener, void* context ) = 0;
		virtual void set_file_listener( const file_listener_t& listener )           = 0;
	};

	// one feature row as the client has it now.
	struct stamp_feature_t {
		int  m_value;
		bool m_available;
		bool m_active;
		// a practice_only row the rules allow where the player is (Funnel
		// into portals in a challenge mode run): written as allowed.
		bool m_run_allowed{ };
	};

	// the client's state the stamps record.
	struct stamp_state_t {
		run_mode_t                                   m_mode;
		run_status_t                                 m_run_status;
		std::array< stamp_feature_t, feature_count > m_features;
		run_mode::badge_t                            m_badge;  // the run badge now
	};

	// the single player start chosen now when it loads a save: the
	// start's id, the time it gives a run and the save file's path.
	struct stamp_run_save_t {
		const char*  m_start{ };
		std::int32_t m_ticks{ };
		std::string  m_path;
	};

	// a loaded native mod: its id and its library's path.
	struct stamp_mod_t {
		std::string m_id;
		std::string m_library;
	};

	struct stamps_sources_t {
		Events*                    m_events{ };
		StampSink*                 m_sink{ };
		std::string                m_version;         // the client's version
		std::vector< std::string > m_binaries;        // the client's own files, for their checksum
		std::string                m_client_library;  // the core library: the record lists it as client_name
		JobQueue*                  m_files{ };  // where signatures are appended (Demos' worker); null: the stamps' own
		// the Portal 2 folder, empty until the game's engine is loaded; the
		// worker asks again until it knows. null: no game files are checked.
		std::string ( *m_game_root )( ){ };

		// the client's mode, run status and feature rows now.
		void ( *m_state )( void* context, stamp_state_t& state ){ };
		void* m_context{ };

		// wall clock in milliseconds; null uses the system clock.
		std::int64_t ( *m_unix_milliseconds )( ){ };

		// the loaded native mods (the mod loader's), with m_context. null:
		// none.
		void ( *m_native_mods )( void* context, std::vector< stamp_mod_t >& mods ){ };

		// whether a module is a server plugin (the engine bridge's). null:
		// none is.
		bool ( *m_server_plugin )( std::uintptr_t base ){ };

		// whether the session is a game test run (-p2sr_test, the run
		// badge's), with m_context. null: "off".
		bool ( *m_test_mode )( void* context ){ };

		// the client settings outside the console the demos record;
		// without a Config, none.
		recorded_settings_t m_settings{ };

		// the modpacks mounted now, first wins, with m_context. null:
		// none.
		void ( *m_modpacks )( void* context, std::vector< stamp::modpack_t >& packs ){ };

		// the Settings rows' values by place holding now, with m_context:
		// written at each file's start. null: none.
		void ( *m_places )( void* context, std::vector< stamp::place_t >& places ){ };

		// the paused ticks the fullgame timer has counted in its running (or
		// last) run, with m_context: a pause's record carries what it added.
		// null: no pause is timed.
		std::int32_t ( *m_timed_pause_ticks )( void* context ){ };

		// the save start chosen for fullgame runs, with m_context: true and
		// save filled when the chosen start loads a save. a run that starts
		// with it records the start, its ticks and the save's hash in every
		// file. null: none.
		bool ( *m_run_save )( void* context, stamp_run_save_t& save ){ };
	};

	// the game files a run's checksums cover, as SourceAutoRecord picks them
	// (scripts, talker files, the DLC folders' VPKs past the two Valve
	// shipped) plus the base game's and its DLCs' own VPK directories, which
	// hold every stock map's CRC: paths relative to it with '/', found under the
	// game folder's portal2* and update folders. Reads the disk: a worker's.
	std::vector< std::string > run_files( const std::string& game_root );

	// whether a path (with '/') is one run_files( ) takes.
	bool run_file( const std::string& path ) noexcept;

	// a feature row's message value: "<value> <active|off|unavailable> <run status>".
	void feature_text( char* out, std::size_t size, feature_t which, const stamp_feature_t& feature ) noexcept;

	// a badge's reasons as text: "; " between them, or "none".
	std::string badge_reasons( std::uint32_t reasons );

	// a loaded module as the record lists it.
	struct stamp_module_t {
		stamp::kind_t m_kind;
		std::string   m_name;
		std::string   m_file;
		std::string   m_path;  // where to hash it
	};

	// what classify( ) compares a library's path with, each folded.
	struct classify_t {
		std::string                          m_client_library;
		std::string                          m_game_root;
		std::vector< std::string >           m_mods;   // the native mods' libraries
		std::map< std::string, std::string > m_names;  // library -> registered name
	};

	// where a library at path belongs in the record (paths with either
	// separator, compared without case): a server plugin by its file name;
	// the client's library under client_name; a native mod's library, under
	// its registered name; anything else in the client's folder (the
	// bundled DXVK, helpers) under no name and anything in the game's
	// folder, each by its path in that folder; else nothing (Steam's, the
	// system's, drivers, the Vulkan loader, overlays). false for nothing.
	bool classify( const classify_t& where, const char* path, bool server_plugin, stamp_module_t& out );

	// a path folded for comparing: '/' separators, lower case.
	std::string fold_path( const std::string& path );

	class DemoStamps final : public PluginDataHost {
	public:
		// the most splits one run's result lists.
		static constexpr std::size_t max_segments{ 64 };
		// the timer entries kept for a recording that hasn't started yet.
		static constexpr std::size_t max_pending{ 8 };
		// the messages kept while a recording doesn't take data.
		static constexpr std::size_t max_queued{ 32 };

		DemoStamps( ) = default;
		~DemoStamps( ) override;
		DemoStamps( const DemoStamps& )            = delete;
		DemoStamps& operator=( const DemoStamps& ) = delete;

		bool install( const stamps_sources_t& sources );
		void remove( );

		bool installed( ) const noexcept {
			return m_installed;
		}

		// a demo file takes the client's data now.
		bool stamping( ) const noexcept {
			return m_stamping;
		}

		// the client settings a demo starting now records (p2sr_demo_settings).
		void print_settings( print_fn_t print, void* context ) const {
			demos::print_settings( m_sources.m_settings, print, context );
		}

		// what is mounted of the modpacks may have changed: a recording
		// writes the list again when it did. Called on the modpacks'
		// changes, never per frame.
		void modpacks_changed( );

		// a key's press or release in Run mode that ran Action commands
		// (stamp::input): at the recording's tick, only while a demo
		// file takes data. Called on key events, never per frame.
		void input( bool pressed, const char* key, const char* actions );

		// the client started or stopped a row's value by place by itself:
		// written at its tick, or at the next file's start. Called
		// at map loads, level starts and ends and mode changes, never per frame.
		void place_changed( const stamp::place_t& change );

		// the checksum of the client's binaries; 0 until the worker has it.
		std::uint32_t binaries_checksum( ) const noexcept {
			return m_binaries_crc.load( std::memory_order_acquire );
		}

		// waits until the worker hashed everything asked of it so far (tests).
		void flush_hashes( ) {
			m_hashing.flush( );
		}

		// PluginDataHost
		bool register_name( const char* library, const char* name, std::uint8_t version ) override;
		bool write( const char* library, const void* data, std::size_t size ) override;
		bool recording( ) const override {
			return m_recording;
		}
		void set_start_listener( start_fn_t listener, void* context ) override;
		void libraries_changed( ) override;

	private:
		struct segment_t {
			char         m_name[ 64 ];
			std::int32_t m_ticks;
		};

		struct pending_t {
			char m_text[ 256 ];
		};

		struct file_sum_t {
			std::string   m_path;
			std::uint32_t m_crc;
		};

		struct binding_t {
			std::string  m_name;
			std::uint8_t m_version;
		};

		void write( const stamp::MessageWriter& message );
		void write_now( const stamp::MessageWriter& message );
		void write_state( bool all );
		void write_files( );
		void write_settings( );
		// the mounted modpacks, when they changed (or always).
		void write_modpacks( bool always );
		void write_places( );
		void timer_entry( const char* event, const char* fields );
		void speedrun( bool finished, std::int32_t ticks );
		void hash_files( );
		// the libraries' (prefetch).
		void hash_paths( const std::vector< std::string >& paths );
		// the loaded libraries the record lists now, each hashed (from the
		// cache, or now for one the worker hasn't seen; zeros and a reason in
		// m_missing for one that can't be read); each also joins m_seen.
		std::vector< stamp::plugin_entry_t > scan( );
		// the record again when it changed (or always).
		void write_record( bool always );
		// the libraries the worker hashes ahead of the next file.
		void prefetch( );
		// null when hashed, or why it couldn't be.
		const char* hash( const std::string& path, blake3_digest_t& digest );
		void        file_ready( );
		void        file_closed( const char* path, bool continues );
		void        seal( std::string path );

		static void on_frame( void* context, const frame_event_t& event );
		static void on_map_loaded( void* context, const map_loaded_event_t& event );
		static void on_timer_start( void* context, const timer_start_event_t& event );
		static void on_timer_split( void* context, const timer_split_event_t& event );
		static void on_timer_reset( void* context, const timer_reset_event_t& event );
		static void on_timer_finish( void* context, const timer_finish_event_t& event );
		static void on_cm_timer_stop( void* context, const cm_timer_stop_event_t& event );
		static void on_restart( void* context, const restart_event_t& event );
		static void on_level_end( void* context, const level_end_event_t& event );
		static void on_client_shutdown( void* context, const client_shutdown_event_t& event );
		static void on_variable( void* context, const char* name, const char* value );
		static void on_setting( void* context, setting_id_t setting );

		stamps_sources_t m_sources{ };
		bool             m_installed{ };

		// a recording runs (m_recording), and its file takes data now.
		bool          m_recording{ };
		bool          m_stamping{ };
		bool          m_files_written{ };
		stamp_state_t m_state{ };

		// the badge last written.
		bool                    m_badge_written{ };
		run_mode::badge_level_t m_badge_level{ };
		std::uint32_t           m_badge_reasons{ };

		// the modpacks last written into this file.
		std::vector< stamp::modpack_t > m_modpacks;

		// a pause going: when it started.
		bool         m_paused{ };
		std::int64_t m_paused_at{ };
		std::int32_t m_paused_counted{ };  // the timer's paused ticks then
		float        m_interval{ 1.0f / 60.0f };

		// the timer run going, for the result message.
		bool                                  m_running{ };
		stamp::MessageWriter                  m_run_save{ };  // the running run's save start
		bool                                  m_has_run_save{ };
		timer_kind_t                          m_timer{ };
		std::array< segment_t, max_segments > m_segments{ };
		std::size_t                           m_segment_count{ };
		std::int32_t                          m_split_ticks{ };  // the run's time at its last split
		std::int32_t                          m_start_tick{ };   // the game tick the run started on
		std::int32_t                          m_tick{ };         // the last frame's
		std::array< pending_t, max_pending >  m_pending{ };
		std::size_t                           m_pending_count{ };

		// what waits for the demo to take data again.
		std::array< stamp::MessageWriter, max_queued > m_queued{ };
		std::size_t                                    m_queued_count{ };
		// what the wait had no room for: how many, and the level
		// change it was across, written once the next file takes data.
		std::uint32_t m_dropped{ };
		char          m_dropped_from[ 64 ]{ };
		char          m_map[ 64 ]{ };       // the last map loaded
		char          m_file_map[ 64 ]{ };  // the map the file now recording started on

		// the record last written into this file, and every library the
		// file has seen (the signature's summary).
		std::vector< stamp::plugin_entry_t > m_record;
		std::vector< stamp::plugin_entry_t > m_seen;
		// the last scan's libraries without a hash: file, reason.
		std::vector< std::pair< std::string, const char* > > m_missing;

		// native mods' names (PluginDataHost): library (folded) -> binding.
		std::map< std::string, binding_t > m_bindings;
		start_fn_t                         m_start_listener{ };
		void*                              m_start_context{ };

		// the worker: the binaries' checksum and the game files' at install,
		// then each library the record lists, once.
		JobQueue                                 m_hashing;
		std::atomic_bool                         m_stop{ };
		std::atomic< std::uint32_t >             m_binaries_crc{ };
		std::atomic_bool                         m_files_ready{ };
		std::vector< file_sum_t >                m_files;  // the worker's until m_files_ready
		std::mutex                               m_hash_mutex;
		std::map< std::string, blake3_digest_t > m_hashes;  // a library's path (folded) -> the hash of its file
	};
}

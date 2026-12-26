#pragma once

#include "blake3.h"
#include "events.h"
#include "feature_table.h"
#include "job_queue.h"
#include "plugin_data_host.h"
#include "run/run_mode.h"
#include "run_id.h"
#include "setting_stamps.h"
#include "stamp_format.h"
#include "stamped_files.h"
#include "store.h"
#include "ticks.h"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <map>
#include <mutex>
#include <string>
#include <vector>

// the client's demo data: every demo the game records, the client's or not, carries what a verifier needs, in
// the moderators' Plugin Demo Data format (stamp_format.h). DemoStamps::install( ) starts it; from then on it
// writes at a file's start, on changes and at its end, never as a matter of course per frame.
namespace p2sr::demos {
	// how the stamps reach the recording: the engine's recorder data (engine/demo_recorder_data.h) behind
	// EngineDemoRecorder.
	class StampSink {
	public:
		using variable_fn_t = void ( * )( void* context, const char* name, const char* value );

		// a demo file takes data now, also one that a savestate load goes on in; a demo file closed (its full path),
		// with whether the recording goes on into another.
		struct file_listener_t {
			void ( *m_ready )( void* context ){ };
			void ( *m_closed )( void* context, const char* path, bool continues ){ };

			// the recording is over without a file to keep: a savestate load went back to before it, or none was open.
			void ( *m_undone )( void* context ){ };
			void* m_context{ };
		};

		virtual ~StampSink( ) = default;

		// custom data can be written now; write( ) is one message.
		virtual bool ready( )                                    = 0;
		virtual bool write( const void* data, std::size_t size ) = 0;

		// the variables a demo records that aren't at their defaults, and from set_variable_listener on, each
		// change of one (null stops).
		virtual void visit_variables( variable_fn_t visit, void* context )          = 0;
		virtual void set_variable_listener( variable_fn_t listener, void* context ) = 0;

		virtual void set_file_listener( const file_listener_t& listener ) = 0;
	};

	// -- what the client tells the stamps --

	// one feature row as the client has it now.
	struct stamp_feature_t {
		int  m_value;
		bool m_available;
		bool m_active;

		// a practice_only row the rules allow where the player is (Funnel into portals in a challenge mode run):
		// written as allowed.
		bool m_run_allowed{ };
	};

	// the client's state the stamps record.
	struct stamp_state_t {
		run_mode_t                                   m_mode;
		run_status_t                                 m_run_status;
		std::array< stamp_feature_t, feature_count > m_features;
		run_mode::badge_t                            m_badge;  // the run badge now
	};

	// the single player start chosen now when it loads a save: the start's id, the time it gives a run and the
	// save file's path.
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

	// the fullgame timer's running (or last) run.
	struct stamp_run_t {
		run_id_t m_id{ };
		bool     m_waits{ };  // it stands still: the level isn't one of the run's
	};

	// every callback with a context gets m_context.
	struct stamps_sources_t {
		Events*    m_events{ };
		StampSink* m_sink{ };

		// the client itself.
		std::string                m_version;
		std::vector< std::string > m_binaries;        // its own files, for their checksum
		std::string                m_client_library;  // the core library: the record lists it as client_name

		// where signatures are appended (Demos' worker); null: the stamps' own.
		JobQueue* m_files{ };

		// the Portal 2 folder, empty until the game's engine is loaded; the worker asks again until it knows.
		// null: no game files are checked.
		std::string ( *m_game_root )( ){ };

		// the client's mode, run status and feature rows now.
		void ( *m_state )( void* context, stamp_state_t& state ){ };
		void* m_context{ };

		// wall clock in milliseconds; null uses the system clock.
		std::int64_t ( *m_unix_milliseconds )( ){ };

		// the loaded native mods (the mod loader's). null: none.
		void ( *m_native_mods )( void* context, std::vector< stamp_mod_t >& mods ){ };

		// whether a module is a server plugin (the engine bridge's). null: none is.
		bool ( *m_server_plugin )( std::uintptr_t base ){ };

		// whether the session is a game test run (-p2sr_test, the run badge's). null: "off".
		bool ( *m_test_mode )( void* context ){ };

		// the client settings outside the console the demos record; without a Config, none.
		recorded_settings_t m_settings{ };

		// the modpacks mounted now, first wins. null: none.
		void ( *m_modpacks )( void* context, std::vector< stamp::modpack_t >& packs ){ };

		// the loaded content mods, and their HUD elements showing now. null: none.
		void ( *m_content_mods )( void* context, std::vector< stamp::content_mod_t >& mods ){ };
		void ( *m_content_hud )( void* context, std::vector< stamp::content_element_t >& elements ){ };

		// the Settings rows' values by place holding now, written at each file's start. null: none.
		void ( *m_places )( void* context, std::vector< stamp::place_t >& places ){ };

		// the paused ticks the fullgame timer has counted in its running (or last) run: a pause's record carries
		// what it added. null: no pause is timed.
		std::int32_t ( *m_timed_pause_ticks )( void* context ){ };

		// the save start chosen for fullgame runs: true and save filled when the chosen start loads a save. a run
		// that starts with it records the start, its ticks and the save's hash in every file. null: none.
		bool ( *m_run_save )( void* context, stamp_run_save_t& save ){ };

		// which fullgame run it is. null: the demos don't say.
		void ( *m_run )( void* context, stamp_run_t& run ){ };
	};

	// a feature row's message value: "<value> <active|off|unavailable> <run status>".
	void feature_text( char* out, std::size_t size, feature_t which, const stamp_feature_t& feature ) noexcept;

	// a badge's reasons as text: "; " between them, or "none".
	std::string badge_reasons( std::uint32_t reasons );

	// -- the feature --

	// writes the client's data into every demo file, and the native mods' own (PluginDataHost). game thread;
	// files are hashed on a worker.
	class DemoStamps final : public PluginDataHost {
	public:
		// the most splits one run's result lists.
		static constexpr std::size_t max_segments{ max_store_splits };

		// the timers' messages kept while no demo takes data.
		static constexpr std::size_t max_pending{ 8 };

		// the messages kept while a recording doesn't take data.
		static constexpr std::size_t max_queued{ 32 };

		DemoStamps( ) = default;
		~DemoStamps( ) override;
		DemoStamps( const DemoStamps& )            = delete;
		DemoStamps& operator=( const DemoStamps& ) = delete;

		bool install( const stamps_sources_t& sources );
		void remove( );

		// what is mounted of the modpacks may have changed: a recording writes the list again when it did.
		// called on the modpacks' changes, never per frame.
		void modpacks_changed( );

		// the content mods' HUD elements may show elsewhere, or not any more: a recording writes them again when they
		// do. called on the HUD's changes, never per frame.
		void content_hud_changed( );

		// a key's press or release in Run mode that ran Action commands (stamp::input): at the recording's tick,
		// only while a demo file takes data. called on key events, never per frame.
		void input( bool pressed, const char* key, const char* actions );

		// the client started or stopped a row's value by place by itself: written at its tick, or at the next
		// file's start. called at map loads, level starts and ends and mode changes, never per frame.
		void place_changed( const stamp::place_t& change );

		// the client settings a demo starting now records (p2sr_demo_settings).
		void print_settings( print_fn_t print, void* context ) const {
			demos::print_settings( m_sources.m_settings, print, context );
		}

		bool installed( ) const noexcept {
			return m_installed;
		}

		// a demo file takes the client's data now.
		bool stamping( ) const noexcept {
			return m_stamping;
		}

		// the checksum of the client's binaries; 0 until the worker has it.
		std::uint32_t binaries_checksum( ) const noexcept {
			return m_binaries_crc.load( std::memory_order_acquire );
		}

		// waits until the worker hashed everything asked of it so far (tests).
		void flush_hashes( ) {
			m_hashing.flush( );
		}

		// PluginDataHost: what the native mods write through.
		bool register_name( const char* library, const char* name, std::uint8_t version ) override;
		bool write( const char* library, const void* data, std::size_t size ) override;
		void set_start_listener( start_fn_t listener, void* context ) override;
		void libraries_changed( ) override;

		bool recording( ) const override {
			return m_recording;
		}

	private:
		struct segment_t {
			char         m_name[ 64 ];
			std::int32_t m_ticks;
		};

		// a timer's run going, for its result message.
		struct run_t {
			bool                                  m_running{ };
			std::array< segment_t, max_segments > m_segments{ };
			std::size_t                           m_segment_count{ };
			std::int32_t                          m_split_ticks{ };  // the run's time at its last split
			std::int32_t                          m_start_tick{ };   // the game tick the run started on
		};

		struct file_sum_t {
			std::string   m_path;
			std::uint32_t m_crc;
		};

		struct binding_t {
			std::string  m_name;
			std::uint8_t m_version;
		};

		bool listen( );

		// one message: now, or once the demo takes data again.
		void write( const stamp::MessageWriter& message );
		void write_now( const stamp::MessageWriter& message );
		void hold( const stamp::MessageWriter& message );
		bool takes_data( ) const;

		// a demo file from its start to its end.
		void file_ready( );
		void file_closed( const char* path, bool continues );
		void recording_undone( );
		void recording_ended( );
		void seal( std::string path );
		void write_client( );
		void write_held( );

		// the client's state, and what it has changed of it.
		void write_state( bool all );
		void write_badge( const run_mode::badge_t& badge );
		void write_files( );
		void write_settings( );
		void write_modpacks( bool always );
		void write_content_mods( );
		void write_content_hud( bool always );
		void write_places( );
		void write_variable( const char* name, const char* value );

		// the timer's entries.
		void                 timer_entry( const char* event, const char* fields );
		void                 timer_message( const stamp::MessageWriter& message );
		void                 speedrun( timer_kind_t timer, bool finished, std::int32_t ticks );
		void                 write_result( const run_t& run, bool whole, std::int32_t ticks );
		void                 attempt_left( );
		void                 run_save_start( );
		void                 run_id_start( const char* category );
		void                 say_run_id( );
		void                 run_so_far( );
		stamp::MessageWriter splits_so_far( ) const;
		void                 drop_pending( );
		void                 pause_changed( bool paused );

		// demo_stamps_record.cpp: the loaded-plugin record.
		// the libraries it lists now, each hashed; each also joins m_seen. one that can't be read has a zero hash,
		// and its reason in m_missing.
		std::vector< stamp::plugin_entry_t > scan( );
		classify_t                           known_libraries( );
		void                                 write_record( bool always );

		// demo_stamps_record.cpp: hashing. hash( ) is null when it could, or why it couldn't.
		const char* hash( const std::string& path, blake3_digest_t& digest );
		bool        hashed_before( const std::string& folded, blake3_digest_t& digest );
		void        prefetch( );

		// demo_stamps_record.cpp: the worker's jobs.
		void        hash_files( );
		void        checksum_binaries( );
		std::string wait_for_game( );
		void        hash_paths( const std::vector< std::string >& paths );

		// the game's events.
		void on_frame( const frame_event_t& event );
		void on_map_loaded( const map_loaded_event_t& event );
		void on_timer_start( const timer_start_event_t& event );
		void on_timer_split( const timer_split_event_t& event );
		void on_timer_reset( const timer_reset_event_t& event );
		void on_timer_finish( const timer_finish_event_t& event );
		void on_cm_timer_stop( const cm_timer_stop_event_t& event );
		void on_restart( const restart_event_t& event );
		void on_level_start( const level_start_event_t& event );
		void on_level_end( const level_end_event_t& event );
		void on_client_shutdown( const client_shutdown_event_t& event );
		void on_setting( setting_id_t setting );

		stamps_sources_t m_sources{ };
		bool             m_installed{ };

		// a recording runs (m_recording), and its file takes data now.
		bool m_recording{ };
		bool m_stamping{ };

		// what this file has: the game files' checksums, the client's state, the modpacks and the badge.
		bool                            m_files_written{ };
		stamp_state_t                   m_state{ };
		std::vector< stamp::modpack_t > m_modpacks;
		bool                            m_badge_written{ };
		run_mode::badge_level_t         m_badge_level{ };
		std::uint32_t                   m_badge_reasons{ };

		// and the content mods' HUD elements.
		std::vector< stamp::content_element_t > m_content_hud;

		// a pause going: when it started, and the timer's paused ticks then.
		bool         m_paused{ };
		std::int64_t m_paused_at{ };
		std::int32_t m_paused_counted{ };
		float        m_interval{ default_interval_per_tick };

		// a run per timer: a fullgame run goes on through the loads, and through a chamber's attempt in between.
		run_t        m_fullgame{ };
		run_t        m_challenge{ };
		std::int32_t m_tick{ };  // the last frame's

		// the fullgame run's save start, written into every file of the run.
		stamp::MessageWriter m_run_save{ };
		bool                 m_has_run_save{ };

		// its id, once in every file of the run: whether this file has it, or the messages waiting for the next one do.
		stamp::MessageWriter m_run_id{ };
		bool                 m_id_written{ };
		bool                 m_id_waits{ };
		bool                 m_in_level{ };

		// the timers' messages waiting for a recording to start, or for its next file.
		std::array< stamp::MessageWriter, max_pending > m_pending{ };
		std::size_t                                     m_pending_count{ };

		// what waits for the demo to take data again.
		std::array< stamp::MessageWriter, max_queued > m_queued{ };
		std::size_t                                    m_queued_count{ };

		// what the wait had no room for: how many, and the level change it was across, written once the next file
		// takes data.
		std::uint32_t m_dropped{ };
		char          m_dropped_from[ 64 ]{ };
		char          m_map[ 64 ]{ };       // the last map loaded
		char          m_file_map[ 64 ]{ };  // the map the file now recording started on

		// the record last written into this file, and every library the file has seen (the signature's summary).
		std::vector< stamp::plugin_entry_t > m_record;
		std::vector< stamp::plugin_entry_t > m_seen;

		// the last scan's libraries without a hash: file, reason.
		std::vector< std::pair< std::string, const char* > > m_missing;

		// native mods' names (PluginDataHost): library (folded) -> binding.
		std::map< std::string, binding_t > m_bindings;
		start_fn_t                         m_start_listener{ };
		void*                              m_start_context{ };

		// the worker: the binaries' checksum and the game files' at install, then each library the record lists,
		// once.
		JobQueue                     m_hashing;
		std::atomic_bool             m_stop{ };
		std::atomic< std::uint32_t > m_binaries_crc{ };
		std::atomic_bool             m_files_ready{ };
		std::vector< file_sum_t >    m_files;  // the worker's until m_files_ready

		// a library's path (folded) -> the hash of its file.
		std::mutex                               m_hash_mutex;
		std::map< std::string, blake3_digest_t > m_hashes;
	};
}

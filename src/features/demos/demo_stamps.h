#pragma once

#include "events.h"
#include "feature_table.h"
#include "run_mode/run_mode.h"
#include "stamp_format.h"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <string>
#include <thread>
#include <vector>

// verification stamps (#583): every demo the client records carries what a
// verifier needs to trust it, in SourceAutoRecord's layout (stamp_format.h):
// the client and its binaries' checksum, run or practice mode and the run
// status, the variables and every feature row at the start and each change
// after, the game files that matter for runs, the timer's events with
// wall-clock times and pauses, and at the stop a checksum of the whole
// file. Only the client's own recordings are stamped: another demo's file
// may be in the game folder, which the client never writes. Writes happen
// at the recording's start, on changes and at its stop, never as a matter
// of course per frame; the checksums of files are taken on a worker. The
// seal at the end is signed (#980) and carries the stamp fields: the run
// badge's worst level and reasons in the recording, test mode and the
// native mods.
namespace p2sr::demos {
	// how the stamps reach the recording: the engine's recorder data
	// (engine/demo_recorder_data.h) behind EngineDemoRecorder.
	class StampSink {
	public:
		using variable_fn_t = void ( * )( void* context, const char* name, const char* value );

		virtual ~StampSink( ) = default;

		// a recording named name (demo_start's) is one of the client's.
		virtual bool ours( const char* name ) = 0;
		// custom data can be written now; write( ) is one message.
		virtual bool ready( )                                    = 0;
		virtual bool write( const void* data, std::size_t size ) = 0;
		// the variables a demo records that aren't at their defaults, and
		// from set_variable_listener on, each change of one (null stops).
		virtual void visit_variables( variable_fn_t visit, void* context )          = 0;
		virtual void set_variable_listener( variable_fn_t listener, void* context ) = 0;
	};

	// one feature row as the client has it now.
	struct stamp_feature_t {
		int  m_value;
		bool m_available;
		bool m_active;
	};

	// the client's state the stamps record.
	struct stamp_state_t {
		run_mode_t                                   m_mode;
		run_status_t                                 m_run_status;
		std::array< stamp_feature_t, feature_count > m_features;
		run_mode::badge_t                            m_badge;  // the run badge now
	};

	// a loaded native mod as a seal records it: its id and its library's
	// SHA-256 as hex.
	struct stamp_mod_t {
		std::string m_id;
		std::string m_sha256;
	};

	struct stamps_sources_t {
		Events*                    m_events;
		StampSink*                 m_sink;
		std::string                m_version;   // the client's version
		std::vector< std::string > m_binaries;  // the client's own files, for their checksum
		// the Portal 2 folder, empty until the game's engine is loaded; the
		// worker asks again until it knows. null: no game files are checked.
		std::string ( *m_game_root )( ){ };

		// the client's mode, run status and feature rows now.
		void ( *m_state )( void* context, stamp_state_t& state );
		void* m_context;

		// wall clock in milliseconds; null uses the system clock.
		std::int64_t ( *m_unix_milliseconds )( ){ };

		// the loaded native mods (the mod loader's), asked as a recording
		// stops, with m_context. null: the seal says unknown_value.
		void ( *m_native_mods )( void* context, std::vector< stamp_mod_t >& mods ){ };

		// whether the session is a game test run (-p2sr_test, the run
		// badge's), asked as a recording stops, with m_context. null: the
		// seal says unknown_value.
		bool ( *m_test_mode )( void* context ){ };
	};

	// the game files a run's checksums cover, as SourceAutoRecord picks them
	// (scripts, talker files, the DLC folders' VPKs past the two Valve
	// shipped) plus the base game's and its DLCs' own VPK directories, which
	// hold every stock map's CRC: paths relative to it with '/', found under the
	// game folder's portal2* and update folders. Reads the disk: a worker's.
	std::vector< std::string > run_files( const std::string& game_root );

	// whether a path (with '/') is one run_files( ) takes.
	bool run_file( const std::string& path ) noexcept;

	// a feature row's entry value: "<value> <active|off|unavailable> <run status>".
	void feature_text( char* out, std::size_t size, feature_t which, const stamp_feature_t& feature ) noexcept;

	// the badge fields of a seal: the level's class and the reasons' texts.
	void badge_fields( run_mode::badge_level_t level, std::uint32_t reasons, stamp::seal_fields_t& fields );

	// the native mods field of a seal: "<id> <sha256>" each, ", " between
	// them, or "none".
	std::string mods_field( const std::vector< stamp_mod_t >& mods );

	class DemoStamps {
	public:
		// the most splits one run's result lists.
		static constexpr std::size_t max_segments{ 64 };
		// the timer entries kept for a recording that isn't ready yet.
		static constexpr std::size_t max_pending{ 8 };

		DemoStamps( ) = default;
		~DemoStamps( );
		DemoStamps( const DemoStamps& )            = delete;
		DemoStamps& operator=( const DemoStamps& ) = delete;

		bool install( const stamps_sources_t& sources );
		void remove( );

		bool installed( ) const noexcept {
			return m_installed;
		}

		// off: nothing more is written; a stamped recording still gets its
		// checksum.
		void set_enabled( bool enabled ) noexcept {
			m_enabled.store( enabled, std::memory_order_relaxed );
		}

		// a recording of ours is being stamped.
		bool stamping( ) const noexcept {
			return m_stamping;
		}

		// the checksum of the client's binaries; 0 until the worker has it.
		std::uint32_t binaries_checksum( ) const noexcept {
			return m_binaries_crc.load( std::memory_order_acquire );
		}

		// the stamp fields of the recording that ran last, for its seal: on
		// the game thread, as it stops.
		stamp::seal_fields_t seal_fields( ) const;

		// appends the signed seal and the checksum to a finished demo of
		// ours. thread-safe: the demos worker calls it before it moves the
		// file. false when the file couldn't be sealed.
		bool seal( const std::string& path, const stamp::seal_fields_t& fields ) const;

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

		void write( const stamp::MessageWriter& message );
		void write_variable( const char* name, const char* value );
		void write_state( bool all );
		void write_files( );
		void timer_entry( const char* event, const char* fields );
		void speedrun( bool finished, std::int32_t ticks );
		void hash_files( );

		static void on_demo_start( void* context, const demo_start_event_t& event );
		static void on_demo_stop( void* context, const demo_stop_event_t& event );
		static void on_frame( void* context, const frame_event_t& event );
		static void on_timer_start( void* context, const timer_start_event_t& event );
		static void on_timer_split( void* context, const timer_split_event_t& event );
		static void on_timer_reset( void* context, const timer_reset_event_t& event );
		static void on_timer_finish( void* context, const timer_finish_event_t& event );
		static void on_cm_timer_stop( void* context, const cm_timer_stop_event_t& event );
		static void on_variable( void* context, const char* name, const char* value );

		stamps_sources_t m_sources{ };
		bool             m_installed{ };
		std::atomic_bool m_enabled{ true };

		// the recording being stamped: ours, and ready for custom data.
		bool          m_stamping{ };
		bool          m_files_written{ };
		stamp_state_t m_state{ };

		// the worst badge the recording had, for its seal.
		bool                    m_badge_seen{ };
		run_mode::badge_level_t m_badge_level{ };
		std::uint32_t           m_badge_reasons{ };

		// a pause going: when it started.
		bool         m_paused{ };
		std::int64_t m_paused_at{ };
		float        m_interval{ 1.0f / 60.0f };

		// the timer run going, for the result message.
		bool                                  m_running{ };
		timer_kind_t                          m_timer{ };
		std::array< segment_t, max_segments > m_segments{ };
		std::size_t                           m_segment_count{ };
		std::int32_t                          m_split_ticks{ };  // the run's time at its last split
		std::int32_t                          m_start_tick{ };   // the game tick the run started on
		std::int32_t                          m_tick{ };         // the last frame's
		std::array< pending_t, max_pending >  m_pending{ };
		std::size_t                           m_pending_count{ };

		// the checksums the worker takes at install.
		std::thread                  m_worker;
		std::atomic_bool             m_stop{ };
		std::atomic< std::uint32_t > m_binaries_crc{ };
		std::atomic_bool             m_files_ready{ };
		std::vector< file_sum_t >    m_files;  // the worker's until m_files_ready
	};
}

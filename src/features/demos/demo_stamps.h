#pragma once

#include "blake3.h"
#include "bridge/command_watch.h"
#include "buttons_down.h"
#include "component.h"
#include "events.h"
#include "feature_table.h"
#include "fullgame/run_history.h"
#include "game_files.h"
#include "gameplay_messages.h"
#include "held_stamps.h"
#include "input_messages.h"
#include "job_queue.h"
#include "plugin_data_host.h"
#include "report.h"
#include "run/run_mode.h"
#include "run_id.h"
#include "run_messages.h"
#include "script_inputs.h"
#include "setting_stamps.h"
#include "stamp_format.h"
#include "stamped_files.h"
#include "store.h"
#include "ticks.h"
#include "timing_messages.h"
#include "timing_meters.h"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <map>
#include <mutex>
#include <string>
#include <vector>

namespace p2sr::fullgame {
	class Timer;
}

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

			// the file takes its last messages now: its level is over, or the recording stops in it.
			void ( *m_closing )( void* context, bool level_over ){ };

			// a savestate load took the file back to an earlier tick: what was written after it is gone.
			void ( *m_rewound )( void* context ){ };

			// the recording is over without a file to keep: a savestate load went back to before it, or none was open.
			void ( *m_undone )( void* context ){ };
			void* m_context{ };
		};

		virtual ~StampSink( ) = default;

		// custom data can be written now; write( ) is one message.
		virtual bool ready( )                                    = 0;
		virtual bool write( const void* data, std::size_t size ) = 0;

		// the variables a demo records that aren't at their defaults, and from set_variable_listener on, each
		// change of one (null stops). visiting is false when some of them may be missing.
		virtual bool visit_variables( variable_fn_t visit, void* context )          = 0;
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
		run_mode_t                                  m_mode;
		run_status_t                                m_run_status;
		std::array< stamp_feature_t, max_features > m_features;
		run_mode::badge_t                           m_badge;  // the run badge now
	};

	// the single player start chosen now when it loads a save: the start's id, the time it gives a run, the save
	// file's name and its hash as this level was loaded from it (zeros: not known).
	struct stamp_run_save_t {
		const char*     m_start{ };
		std::int32_t    m_ticks{ };
		std::string     m_file;
		blake3_digest_t m_hash{ };
	};

	// a loaded native mod: its id and its library's path.
	struct stamp_mod_t {
		std::string m_id;
		std::string m_library;
	};

	// the fullgame timer's running (or last) run.
	struct stamp_run_t {
		run_id_t     m_id{ };
		bool         m_waits{ };  // it stands still: the level isn't one of the run's
		std::int32_t m_ticks{ };  // its time now

		// its visits (null: not known), what it is timed by, and whose recording this is.
		const fullgame::run_history_t* m_history{ };
		fullgame::run_rules_t          m_rules{ };
		stamp::run_side_t              m_side{ };

		bool m_unknown{ };  // while no run goes: a coop guest whose host may have one it didn't send
	};

	// the timer's. sent: this coop host sent it to its partner.
	stamp_run_t stamp_of( const fullgame::Timer& timer, const game_state_t& game, bool sent );

	// what the client sees of a frame, for the timing messages.
	struct stamp_frame_t {
		// the seconds the engine measured for it, and what it counted them as within its limits.
		bool  m_times_known{ };
		float m_passed{ };
		float m_counted{ };

		// what the next one is counted under.
		stamp::frame_setup_t m_setup{ };

		// for a pause: what is counted up, whether the fullgame timer's rules count one here, and what holds the game
		// (null: not known).
		pause_counts_t m_pause_counts{ };
		bool           m_pauses_count{ };
		const char*    m_pause_cause{ };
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

		// the client's own data, which demos call "client".
		std::string m_client_folder;

		// what the game looks in for its files now; false when it doesn't say. null: the demos say that it isn't known.
		bool ( *m_mounted )( void* context, mounted_content_t& content ){ };

		// why nobody tells of the scripts (script_input), null while somebody does. without this: nobody does.
		const char* ( *m_scripts_problem )(void* context){ };

		// the client's mode, run status and feature rows now.
		void ( *m_state )( void* context, stamp_state_t& state ){ };
		void* m_context{ };

		// wall clock in milliseconds; null uses the system clock.
		std::int64_t ( *m_unix_milliseconds )( ){ };

		// what the client's pieces are really doing now. null: the demos don't say.
		void ( *m_report )( void* context, Report& report ){ };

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

		// the custom actions that could run now (stamp::custom_action), written at each file's start. null: none.
		void ( *m_ready_actions )( void* context, std::vector< stamp::MessageWriter >& actions ){ };

		// asked once a frame. null: no frame's length is known, and no pause is timed.
		void ( *m_frame )( void* context, stamp_frame_t& frame ){ };

		// the save start chosen for fullgame runs: true and save filled when the chosen start loads a save. a run
		// that starts with it records the start, its ticks and the save's hash in every file. null: none.
		bool ( *m_run_save )( void* context, stamp_run_save_t& save ){ };

		// which fullgame run it is. null: the demos don't say.
		void ( *m_run )( void* context, stamp_run_t& run ){ };

		// what the client sees of the level, asked once a frame. null: the demos don't say.
		void ( *m_sight )( void* context, gameplay_sight_t& sight ){ };

		// why the client doesn't hear of the console's commands, and of those the game refused; null while it does. null:
		// the demos don't say.
		void ( *m_command_sight )( void* context, const char*& problem, const char*& refusals_problem ){ };

		// a file begins, or goes on elsewhere: whoever tells of the level tells once more what is there. null: nobody does.
		void ( *m_look_again )( void* context ){ };

		// a demo that closed lacks some of this data or its signature. once per recording. null: nobody is told.
		void ( *m_incomplete )( void* context ){ };
	};

	// a feature row's message value: "<value> <active|off|unavailable> <run status>".
	void feature_text( char* out, std::size_t size, feature_t which, const stamp_feature_t& feature ) noexcept;

	// a badge's reasons as text: "; " between them, or "none".
	std::string badge_reasons( std::uint32_t reasons );

	// -- the feature --

	// writes the client's data into every demo file, and the native mods' own (PluginDataHost). game thread;
	// files are hashed on a worker.
	class DemoStamps final : public SelfAdding< DemoStamps, Component >, public PluginDataHost {
	public:
		// the most splits one run's result lists.
		static constexpr std::size_t max_segments{ max_store_splits };

		DemoStamps( );
		~DemoStamps( ) override;

		void install( ) override;
		bool install( const stamps_sources_t& sources );
		void remove( ) override;
		void first_frame( ) override;
		void follow( ) override;

		// what is mounted of the modpacks may have changed: a recording writes the list again when it did.
		// called on the modpacks' changes, never per frame.
		void modpacks_changed( );

		// the game made a script machine, for "server" or "client"; it is gone; and a text the game gives it to compile.
		void script_machine_made( const void* machine, const char* owner );
		void script_machine_gone( const void* machine );
		void script_input( const void* machine, const char* name, const char* text );

		// demo_stamps_gameplay.cpp: what happens in the level (GameplayWatch), and a slot of its entities got the serial that
		// the player asked for.
		void entity_input( const seen_input_t& input );
		void portal_seen( const seen_portal_t& portal );
		void crouch_fly_seen( const seen_crouch_fly_t& crouch_fly );
		void challenge_finished( const cm_finish_t& finish, std::int32_t tick );
		void serial_applied( std::int32_t slot, std::int32_t serial );

		// the content mods' HUD elements may show elsewhere, or not any more: a recording writes them again when they
		// do. called on the HUD's changes, never per frame.
		void content_hud_changed( );

		// the mode or a feature row is another now: written at once, so one that is back before the next frame is in the
		// demo too. called as the client applies its rows, never per frame.
		void state_changed( );

		// demo_stamps_input.cpp: the console ran a command, or the game refused it, for this reason. also without a
		// recording: one that starts later in the level has it too.
		void command_seen( const seen_command_t& command, const char* refusal );

		// a custom action ran or ended (custom_actions::run_text), or could run from now on (ready_actions).
		void action_ran( std::uint32_t id, const std::string& run );

		// so many keys went down or up that the client doesn't know all of them.
		void keys_lost( std::uint32_t count );

		// a key's press or release in Run mode that ran Action commands (stamp::input): at its tick. called on key events,
		// never per frame.
		void input( bool pressed, const char* key, const char* actions );

		// the client started or stopped a row's value by place by itself: written at its tick, or at the next
		// file's start. called at map loads, level starts and ends and mode changes, never per frame.
		void place_changed( const stamp::place_t& change );

		// the pictures of a recorded setting were loaded: at their tick.
		void write_pictures( const char* setting );

		// the client settings a demo starting now records (p2sr_demo_settings).
		void print_settings( print_fn_t print, void* context ) const {
			demos::print_settings( m_sources.m_settings, print, context );
		}

		// a demo file takes the client's data now.
		bool stamping( ) const noexcept {
			return m_stamping;
		}

		// the checksum of the client's binaries; 0 until the worker has it.
		std::uint32_t binaries_checksum( ) const noexcept {
			return m_binaries_crc.load( std::memory_order_acquire );
		}

		// waits until the workers hashed everything asked of them so far (tests).
		void flush_hashes( ) {
			m_hashing.flush( );
			m_scripts.flush( );
		}

		// PluginDataHost: what the native mods write through (demo_stamps_mods.cpp).
		bool register_name( const char* library, const char* name, std::uint8_t version ) override;
		bool write( const char* library, const void* data, std::size_t size ) override;
		void set_start_listener( start_fn_t listener, void* context ) override;
		void libraries_changed( ) override;

		bool recording( ) const override {
			return m_recording;
		}

		// whether a file wants what happens in the level: from when it opens, also before its first tick.
		bool watching( ) const noexcept {
			return m_recording || m_file_waits;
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

		struct binding_t {
			std::string  m_name;
			std::uint8_t m_version;
		};

		// demo_stamps_client.cpp: what it hears of the game and asks of the client.
		stamps_sources_t client_sources( ) const;
		void             listen_to_scripts( );
		void             listen_to_gameplay( );
		void             leave_game( );
		void             command_ran( const seen_command_t& command );

		bool listen( );

		// one message: now, or once the demo takes data again. true when it's in the demo. write keeps it for the level's
		// history too, when it is of something that was done; put doesn't.
		bool            write( const stamp::MessageWriter& message, stream_t stream );
		bool            put( const stamp::MessageWriter& message, stream_t stream );
		bool            settle( );
		bool            takes_data( ) const;
		stamp::moment_t now( ) const;

		// a demo file from its start to its end.
		void file_ready( );
		void start_file( );
		void file_closing( bool level_over );
		void file_rewound( );
		void file_closed( const char* path, bool continues );
		void recording_undone( );
		void recording_ended( );
		void seal( std::string path );
		void write_client( );
		void tell_incomplete( );

		// demo_stamps_input.cpp: what was done in the level so far, for a recording that starts later.
		void restart_history( const char* why );
		void remember( const stamp::MessageWriter& message, stream_t stream );
		void add_history( HeldStamps& waited ) const;
		void start_input( );
		void write_buttons( );

		// the client's state, and what it has changed of it.
		void write_state( bool all );
		void write_reports( bool all );
		void write_report( const char* name, const char* text );
		void write_badge( const run_mode::badge_t& badge );
		void write_settings( );
		void write_modpacks( bool always );
		void write_content_mods( );
		void write_content_hud( bool always );
		void write_places( );
		void write_ready_actions( );
		void write_variable( const char* name, const char* value );

		// demo_stamps_content.cpp: the game's files, VPKs and scripts.
		bool follow_mounts( );
		void mounts_changed( );
		void write_mounts( );
		void write_files( );
		void write_scan( const content_scan_t& scan );
		void start_scripts( );
		void write_scripts( );
		void lose_scripts( std::uint32_t count );

		// demo_stamps_timer.cpp: the timer's entries.
		void timer_entry( const char* event, const char* fields );
		void speedrun( timer_kind_t timer, bool finished, std::int32_t ticks );
		void write_splits( const run_t& run, bool finished, std::int32_t rest = 0 );

		// demo_stamps_run.cpp: the fullgame run the demo is of.
		stamp_run_t run_now( ) const;
		void        start_run( const char* category );
		void        run_save_start( );
		void        end_run( bool finished, std::int32_t ticks );
		void        run_so_far( );
		void        close_run( );
		void        follow_run( );
		void        write_run( const stamp_run_t& run );
		void        write_visits( const stamp_run_t& run );
		void        write_run_state( const stamp_run_t& run, stamp::run_state_t state, std::int32_t ticks );
		bool        run_written( ) const noexcept;

		// demo_stamps_timing.cpp: the game's speed, its frames and its pauses.
		void start_timing( );
		void finish_timing( );
		void time_frame( const frame_event_t& event );
		void keep_first_frame( const frame_event_t& event, const stamp_frame_t& frame );
		void write_frame( const frame_event_t& event, const stamp_frame_t& frame );
		void add_clamped( const frame_event_t& event, const stamp_frame_t& frame );
		void write_clamped( );
		void measure_speed( const frame_event_t& event );
		void interrupt_speed( );
		void follow_pause( const frame_event_t& event, const stamp_frame_t& frame, bool came_in );
		void describe_pause( const game_state_t& state, const stamp_frame_t& frame );
		void write_pause( bool goes_on );

		// demo_stamps_gameplay.cpp: what happens in the level.
		void start_gameplay( );
		void follow_gameplay( );
		void write_inputs( );
		void partner_finished( const timer_finish_event_t& event );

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
		void attempt_left( );

		stamps_sources_t m_sources{ };
		bool             m_installed{ };
		bool             m_hears_game{ };  // the game's listeners are its own

		// a file is open and hasn't had its first tick yet.
		bool m_file_waits{ };

		// a recording runs (m_recording), and its file takes data now, until its last message (m_ended).
		bool m_recording{ };
		bool m_stamping{ };
		bool m_ended{ };
		bool m_opening{ };  // what the file starts with is being written

		// a closed demo lacks something the player hasn't been told of (also the worker's word), and whether they were
		// told of one in this recording.
		std::atomic_bool m_incomplete{ };
		bool             m_told_incomplete{ };

		// what this file has: the game files' checksums (of what is mounted now), the client's state, the modpacks and the
		// badge.
		bool                            m_files_written{ };
		stamp_state_t                   m_state{ };
		std::vector< stamp::modpack_t > m_modpacks;
		Report                          m_report;
		std::int32_t                    m_reported_tick{ };
		bool                            m_badge_written{ };
		run_mode::badge_level_t         m_badge_level{ };
		std::uint32_t                   m_badge_reasons{ };

		// and the content mods' HUD elements.
		std::vector< stamp::content_element_t > m_content_hud;

		// a level is played, how long its ticks are and whose they are: the server's, or a guest's own.
		bool  m_playing{ };
		bool  m_server_ticks{ };
		float m_interval{ default_interval_per_tick };

		// the game's speed, and the pause going.
		SpeedMeter m_speed{ };
		PauseMeter m_pause{ };

		// what frames are counted under, and the level's first one.
		stamp::frame_setup_t m_setup{ };
		stamp::first_frame_t m_first_frame{ };
		bool                 m_setup_written{ };
		bool                 m_first_frame_written{ };

		// the frames the engine clamped, until they go in together.
		std::array< stamp::clamped_frame_t, stamp::max_clamped > m_clamped{ };
		std::size_t                                              m_clamped_count{ };
		double                                                   m_clamped_time{ };    // since the first of them
		bool                                                     m_clamped_paused{ };  // they are a pause's

		// the entity inputs that go in together, what the client sees of the level, and whether it told of the challenge mode
		// finish that ends the run now.
		stamp::InputGroup m_inputs;
		gameplay_sight_t  m_sight{ };
		bool              m_sight_written{ };
		bool              m_finish_told{ };

		// a run per timer: a fullgame run goes on through the loads, and through a chamber's attempt in between.
		run_t        m_fullgame{ };
		run_t        m_challenge{ };
		std::int32_t m_tick{ };  // the last frame's

		// the fullgame run's save start, written into every file of the run.
		stamp::MessageWriter m_run_save{ };
		bool                 m_has_run_save{ };

		// its id, once in every file of the run, and what this file has of it.
		stamp::MessageWriter m_run_id{ };
		char                 m_run_category[ max_store_category ]{ };
		bool                 m_id_written{ };
		stamp_run_t          m_run_told{ };
		std::size_t          m_visits_written{ };
		bool                 m_in_level{ };

		// what the game looks in as the client last knew it, what it found there, and the scripts.
		content_places_t m_places;
		GameFiles        m_files;
		ScriptInputs     m_scripts;

		// what the player and the client did since the level began to load, and with what it began.
		struct history_start_t {
			const char*     m_why{ "the client came in" };
			stamp::moment_t m_moment{ };
			ButtonsDown     m_buttons;
		};

		HeldStamps      m_history;
		history_start_t m_history_start;
		ButtonsDown     m_buttons;

		// what waits for the demo to take data again. the runs' own messages wait for a recording to start too.
		HeldStamps m_held;
		char       m_map[ 64 ]{ };  // the last map loaded

		// the record last written into this file, and every library the file has seen (the signature's summary).
		std::vector< stamp::plugin_entry_t > m_record;
		std::vector< stamp::plugin_entry_t > m_seen;

		// the last scan's libraries without a hash: file, reason.
		std::vector< std::pair< std::string, const char* > > m_missing;

		// native mods' names (PluginDataHost): library (folded) -> binding.
		std::map< std::string, binding_t > m_bindings;
		start_fn_t                         m_start_listener{ };
		void*                              m_start_context{ };

		// the worker: the binaries' checksum and a look at the game files at install, then each library the record lists,
		// once, and another look when something else is mounted.
		JobQueue                     m_hashing;
		std::atomic_bool             m_stop{ };
		std::atomic< std::uint32_t > m_binaries_crc{ };

		// a library's path (folded) -> the hash of its file.
		std::mutex                               m_hash_mutex;
		std::map< std::string, blake3_digest_t > m_hashes;
	};
}

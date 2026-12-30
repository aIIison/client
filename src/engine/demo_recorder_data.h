#pragma once

#include "typed_hook.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>

namespace p2sr {

	namespace sdk {
		class CDemoRecorder;
		class ICvar;
	}

	// writes custom data into the engine's recording as SourceAutoRecord does, so stock Portal 2 still plays the demo
	// (docs/re/engine_events.md). a level change goes on in a new file: the old one closes at SIGNONSTATE_NEW, and
	// "<name>_<n>.dem" opens at SIGNONSTATE_FULL. the engine bridge owns this and reports both; game thread only.
	class DemoRecorderData {
	public:
		// the most bytes one write takes, after the 8 cursor bytes that callback 0 of the recorder reads first.
		static constexpr std::size_t max_data{ 2048 };

		// a variable's name and value as text, borrowed for the call.
		using variable_fn_t = void ( * )( void* context, const char* name, const char* value );

		// a demo file's life. each function may be null.
		struct file_listener_t {
			// the recording, or its file for the next level, takes custom data from now on.
			void ( *m_ready )( void* context ){ };

			// the file still takes data, for the last time: its level is over (whether the recording goes on into
			// another isn't known yet), or the recording stops in it.
			void ( *m_closing )( void* context, bool level_over ){ };

			// the engine closed a file, and its own stop ran. path is the full one, borrowed for the call; continues
			// when the recording goes on into the next level's file.
			void ( *m_closed )( void* context, const char* path, bool continues ){ };

			// whether the file is the client's own, which a copy may replace; the player's is never touched.
			bool ( *m_ours )( void* context, const char* path ){ };

			// the recording is over without a file to keep: a savestate load went back to before it, and path is the
			// file that stays without an end. path is empty when none was open: the engine couldn't open one, or it
			// stopped before the first or between two levels.
			void ( *m_undone )( void* context, const char* path ){ };

			// a savestate load brought back a recording that was stopped since. true: it goes on, and path is a new
			// file once it closes. false: it ends here, unwritten.
			bool ( *m_brought_back )( void* context, const char* path ){ };

			// a savestate load took the open file back to an earlier tick: what was written after it is gone.
			void ( *m_rewound )( void* context ){ };

			void* m_context{ };
		};

		// the recording that runs, as a savestate keeps it.
		struct recording_t {
			std::uint32_t m_number{ };       // which one of the session's; 0: none runs
			char          m_name[ 260 ]{ };  // as StartRecording had it
			int           m_file{ };         // its file for this level: 1, then 2 after a level change, ...
			bool          m_file_open{ };
			bool          m_takes_data{ };
		};

		DemoRecorderData( ) = default;
		~DemoRecorderData( );
		DemoRecorderData( const DemoRecorderData& )            = delete;
		DemoRecorderData& operator=( const DemoRecorderData& ) = delete;

		// hooks the recorder's RecordCustomData, to keep the radial menu's last cursor, which every write leads with.
		// false when it can't be hooked.
		bool install( sdk::CDemoRecorder* recorder, sdk::ICvar* cvar );
		void remove( );

		bool installed( ) const noexcept {
			return m_recorder != nullptr;
		}

		// the folder a relative demo name is recorded to: the engine's game folder (IVEngineClient::GetGameDirectory),
		// read when a file closes.
		void set_game_directory( const char* folder ) noexcept {
			m_game_directory = folder;
		}

		void set_file_listener( const file_listener_t& listener ) noexcept {
			m_file_listener = listener;
		}

		// from the bridge's StartRecording, SetSignonState and StopRecording hooks, each after the engine's own. custom
		// data can be written from the full update a recording starts or goes on with, when its file opens and gets its
		// custom data table, until the next level's sign-on or the stop, which close the file.
		void started( const char* name ) noexcept;
		void signon_state( int state, bool recording );
		void stopped( );

		// from the bridge as the level ends, after everyone heard of it (level_over), and before the engine's own
		// StopRecording.
		void closing( bool level_over );

		// in place of signon_state, when the engine couldn't open the file at that full update: there is no recording.
		void failed( );

		const recording_t& recording( ) const noexcept {
			return m_recording;
		}

		// a load put the engine's recorder back to where it was at the savestate, with this recording. false: that one
		// was stopped since, and has to be stopped again without a word.
		bool savestate_loaded( const recording_t& saved );

		// the full path of the recording's file for this level, as the engine names it: "<name>.dem", then
		// "<name>_<n>.dem". empty when nothing records.
		std::string file_path( ) const;

		// a recording runs and takes custom data now: its file is open and its tick isn't below 0. the tick is below 0
		// while a level change winds the file down, before the next level's sign-on closes it.
		bool ready( ) const;

		// one custom data message at the recording's current tick: callback 0's 8 cursor bytes, then data. false when
		// not ready or too long.
		bool write( const void* data, std::size_t size );

		// visits every console variable a demo records (not FCVAR_DONTRECORD) whose value isn't its default, as SAR
		// lists them at a demo's start. false when it couldn't go through all of them.
		bool visit_variables( variable_fn_t visit, void* context ) const;

		// from now on every change of such a variable reaches listener, on the game thread only; null stops it.
		void set_variable_listener( variable_fn_t listener, void* context );

	private:
		static void RecordCustomData( sdk::CDemoRecorder* recorder, int callback, const void* data,
		                              unsigned long size );

		static inline Hook< void( sdk::CDemoRecorder*, int callback, const void* data, unsigned long size ) > m_RecordCustomData;

		static void variable_changed( void* variable, const char* old_text, float old_value );

		static DemoRecorderData* m_instance;

		void close_file( bool continues );

		sdk::CDemoRecorder*                      m_recorder{ };
		sdk::ICvar*                              m_cvar{ };
		const char*                              m_game_directory{ };
		file_listener_t                          m_file_listener{ };
		recording_t                              m_recording{ };
		std::uint32_t                            m_recordings{ };  // started in this session
		std::uint32_t                            m_game_thread{ };
		std::array< std::uint8_t, 8 >            m_cursor{ };  // callback 0's last data: the radial menu cursor
		std::array< std::uint8_t, 8 + max_data > m_buffer{ };
		variable_fn_t                            m_listener{ };
		void*                                    m_listener_context{ };
		bool                                     m_listening{ };
	};
}

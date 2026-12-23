#pragma once

#include "abi.h"
#include "hook.h"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <string>

namespace p2sr {

	namespace sdk {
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

			// the engine closed a file, and its own stop ran. path is the full one, borrowed for the call; continues
			// when the recording goes on into the next level's file.
			void ( *m_closed )( void* context, const char* path, bool continues ){ };

			// whether the file is the client's own, which a copy may replace; the player's is never touched.
			bool ( *m_ours )( void* context, const char* path ){ };

			// a savestate load went back to before the recording: its file stays without an end. path is empty when
			// none was open.
			void ( *m_undone )( void* context, const char* path ){ };

			// a savestate load brought back a recording that was stopped since. true: it goes on, and path is a new
			// file once it closes. false: it ends here, unwritten.
			bool ( *m_brought_back )( void* context, const char* path ){ };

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

		// hooks the recorder's RecordCustomData slot, to keep the radial menu's last cursor, which every write leads
		// with. false when the slot isn't known on this OS (0) or can't be hooked.
		bool install( void* recorder, std::size_t record_custom_data_slot, sdk::ICvar* cvar );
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
		// lists them at a demo's start.
		bool visit_variables( variable_fn_t visit, void* context ) const;

		// from now on every change of such a variable reaches listener, on the game thread only; null stops it.
		void set_variable_listener( variable_fn_t listener, void* context );

	private:
		using record_custom_data_fn_t = void( P2SR_THISCALL* )( void* self, int callback, const void* data,
		                                                        unsigned long size );

		static void P2SR_THISCALL_HOOK RecordCustomData( void* self P2SR_EDX, int callback, const void* data,
		                                                 unsigned long size );
		static void P2SR_CDECL         VariableChanged( void* variable, const char* old_text, float old_value );

		static DemoRecorderData* m_instance;

		// it outlives remove( ): a later hook on top of ours keeps calling it.
		static std::atomic< record_custom_data_fn_t > m_original;

		void close_file( bool continues );

		void*                                    m_recorder{ };
		sdk::ICvar*                              m_cvar{ };
		VmtHook                                  m_hook;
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

#pragma once

#include "demos/demos.h"
#include "events.h"
#include "store.h"
#include "test_demo_files.h"
#include "test_support.h"
#include "text.h"

#include <cstdint>
#include <filesystem>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

// the demos part with a recorder made here, for the tests of what it records.
namespace p2sr::tests {
	// the engine's recorder: one file per level, "<name>.dem", "<name>_2.dem" and on. a level's sign-on closes the file
	// and the next full update opens another; each lands in a fake game folder as it closes. a start says nothing of a
	// file that can't be opened, as in the engine: that comes with the full update.
	class FakeRecorder final : public demos::DemoRecorder {
	public:
		explicit FakeRecorder( std::filesystem::path folder ) : m_folder( std::move( folder ) ) {
		}

		bool start( const char* name ) override {
			m_name = name;
			m_names.push_back( name );
			m_file      = 1;
			m_recording = true;
			m_open      = can_open( );  // the full update it asks for comes in a few ticks
			++m_starts;

			return true;
		}

		void stop( ) override {
			++m_stops;
			engine_stop( );
		}

		void set_recording_listener( const recording_listener_t& listener ) override {
			m_listener = listener;
		}

		// a savestate load back into the recording it was saved in, which may have been stopped since; what else
		// records now never happened. false: it stays stopped.
		bool load_savestate( const std::string& saved ) {
			if( m_recording && m_name == saved )
				return true;

			if( m_recording )
				m_listener.m_undone( m_listener.m_context, m_open ? file_path( ).c_str( ) : "" );

			m_name      = saved;
			m_file      = 1;
			m_recording = m_listener.m_brought_back( m_listener.m_context );
			m_open      = m_recording;

			return m_recording;
		}

		// the open recording's file, as the engine has it on disk while it writes.
		std::string file_path( ) const {
			const std::string file = m_name + ( m_file > 1 ? "_" + std::to_string( m_file ) : "" ) + ".dem";
			return ( m_folder / file ).u8string( );
		}

		// SIGNONSTATE_NEW of the next level: the open file closes.
		void sign_on_new( ) {
			if( !m_open )
				return;

			close( true );
			++m_file;
			++m_continued;
		}

		// SIGNONSTATE_FULL: the recording opens its file for this level, or there is no recording.
		void full_update( ) {
			m_open = m_recording && can_open( );

			if( m_recording && !m_open ) {
				m_recording = false;
				m_listener.m_undone( m_listener.m_context, "" );
			}

			if( m_open && m_listener.m_opened )
				m_listener.m_opened( m_listener.m_context );
		}

		// the engine stops the recording itself: a disconnect, `stop`. one without an open file says so.
		void engine_stop( ) {
			const bool without_file = std::exchange( m_recording, false ) && !m_open;

			if( m_open )
				close( false );
			else if( without_file && m_listener.m_undone )
				m_listener.m_undone( m_listener.m_context, "" );
		}

		std::filesystem::path      m_folder;
		std::string                m_name;
		std::vector< std::string > m_names;  // every recording's name, in order
		int                        m_starts{ };
		int                        m_stops{ };
		int                        m_continued{ };  // files closed with the recording going on
		bool                       m_recording{ };

	private:
		// the engine makes no folder.
		bool can_open( ) const {
			std::error_code error;
			return std::filesystem::is_directory( std::filesystem::u8path( file_path( ) ).parent_path( ), error );
		}

		void close( bool continues ) {
			m_open = false;

			const std::string                 path  = file_path( );
			const std::vector< std::uint8_t > bytes = demo_bytes( "sp_a1_intro2", 565 );
			write_file( path, std::string( bytes.begin( ), bytes.end( ) ) );

			if( m_listener.m_closed )
				m_listener.m_closed( m_listener.m_context, path.c_str( ), continues );
		}

		int                  m_file{ };
		bool                 m_open{ };
		recording_listener_t m_listener{ };
	};

	inline std::int64_t g_clock{ 1700000000 };

	// the demos part over a fake recorder, a store and its own folder.
	struct recording_rig_t {
		explicit recording_rig_t( const char* name ) : m_folder( name ) {
			std::error_code error;
			std::filesystem::create_directories( m_root / "game", error );
		}

		// the store's writes land; then the next prune sees them.
		void reopen_store( ) {
			m_store.close( );
			m_store.open( m_user.c_str( ) );
		}

		TempFolder                  m_folder;
		const std::filesystem::path m_root{ std::filesystem::u8path( m_folder.path( ) ) };
		const std::string           m_user{ m_root.u8string( ) };
		Events                      m_events;
		Store                       m_store;
		FakeRecorder                m_recorder{ m_root / "game" };
		demos::Demos                m_demos;
	};

	// a demo in the index, the newest so far.
	inline void index_demo( Store& store, const std::string& file, const char* map, bool pb ) {
		demo_t demo{ };
		copy_text( demo.m_file, file );
		copy_text( demo.m_map, map );
		demo.m_ticks       = 565;
		demo.m_recorded_at = ++g_clock;
		demo.m_pb          = pb;
		store.record_demo( demo );
	}
}

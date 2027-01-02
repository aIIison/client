#pragma once

#include "demo_recorder_data.h"
#include "demos/stamp_format.h"
#include "fake_game.h"
#include "files.h"

#include "../test_demo_files.h"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

namespace p2sr::tests {
	// one custom data frame as the recorder writes it: a callback, the cursor, then the message.
	inline void add_custom( std::vector< std::uint8_t >& bytes, std::int32_t tick, const std::uint8_t* data,
	                        std::size_t size, std::int32_t callback = 0 ) {
		add_frame( bytes, sdk::dem_customdata, tick );
		add_int( bytes, callback );
		add_int( bytes, static_cast< std::int32_t >( demos::stamp::cursor_bytes + size ) );
		bytes.insert( bytes.end( ), demos::stamp::cursor_bytes, 0 );

		if( size )
			bytes.insert( bytes.end( ), data, data + size );
	}

	// the game's demo recorder while this is there: one file per level, "<name>.dem", "<name>_2.dem" and on. a level's
	// sign-on closes the file and the next full update opens another.
	class FakeRecorder {
	public:
		~FakeRecorder( ) {
			m_game.m_recorder = nullptr;
		}

		explicit FakeRecorder( FakeGame& game ) : m_game{ game } {
			game.m_recorder = this;
		}

		FakeRecorder( const FakeRecorder& )            = delete;
		FakeRecorder& operator=( const FakeRecorder& ) = delete;

		// -- what the client asks of it --

		// a start says nothing of a file that can't be opened, as in the engine: that comes with the full update it asks
		// for, a few ticks later.
		bool start( const char* name ) {
			m_name = name;
			m_names.push_back( name );
			m_file      = 1;
			m_recording = true;
			m_open      = can_open( );
			m_ready     = false;
			m_bytes     = m_start;
			++m_starts;

			return true;
		}

		void stop( ) {
			++m_stops;
			engine_stop( );
		}

		bool takes_data( ) const {
			return m_ready && m_takes;
		}

		bool write( const void* data, std::size_t size ) {
			if( m_refuses )
				return false;

			add_custom( m_bytes, m_tick, static_cast< const std::uint8_t* >( data ), size );
			++m_writes;

			for( const demos::stamp::MessageWriter& next : std::exchange( m_after_next, { } ) )
				add_custom( m_bytes, m_tick, next.data( ), next.size( ) );

			return true;
		}

		bool visit_variables( DemoRecorderData::variable_fn_t visit, void* context ) const {
			if( m_variables ) {
				visit( context, "sv_cheats", "0" );
				visit( context, "fps_max", "300" );
			}

			return m_lists;
		}

		// -- what the game does --

		// the file takes data from here on: the recording that runs, or one of the player's.
		void open( ) {
			m_open  = true;
			m_ready = true;
			m_bytes = m_start;

			if( m_files.m_ready )
				m_files.m_ready( m_files.m_context );
		}

		// the file's last messages come now: its level is over, or the recording stops in it.
		void end_file( bool level_over ) {
			if( m_files.m_closing )
				m_files.m_closing( m_files.m_context, level_over );
		}

		// the engine writes its stop and closes the file at path.
		void close( const std::string& path, bool continues ) {
			end_file( continues );
			m_open  = false;
			m_ready = false;

			add_frame( m_bytes, sdk::dem_stop, m_tick );
			write_file( path, std::string( m_bytes.begin( ), m_bytes.end( ) ) );

			if( m_files.m_closed )
				m_files.m_closed( m_files.m_context, path.c_str( ), continues );
		}

		// the recording is over without a file to keep.
		void undo( const std::string& path = "" ) {
			m_recording = false;
			m_open      = false;
			m_ready     = false;

			if( m_files.m_undone )
				m_files.m_undone( m_files.m_context, path.c_str( ) );
		}

		// SIGNONSTATE_NEW of the next level: the open file closes.
		void sign_on_new( ) {
			if( !m_open )
				return;

			close( file_path( ), true );
			++m_file;
			++m_continued;
		}

		// SIGNONSTATE_FULL: the recording opens its file for this level, or there is no recording.
		void full_update( ) {
			if( !m_recording || m_ready )
				return;

			if( can_open( ) )
				open( );
			else
				undo( );
		}

		// the engine stops the recording itself: a disconnect, `stop`. one without an open file says so.
		void engine_stop( ) {
			if( !std::exchange( m_recording, false ) )
				return;

			if( m_open )
				close( file_path( ), false );
			else
				undo( );
		}

		// a savestate load back into the recording it was saved in, which may have been stopped since; what else records
		// now never happened. false: it stays stopped.
		bool load_savestate( const std::string& saved ) {
			if( m_recording && m_name == saved )
				return true;

			if( m_recording )
				undo( m_open ? file_path( ) : "" );

			m_name      = saved;
			m_file      = 1;
			m_bytes     = m_start;
			m_recording = m_files.m_brought_back( m_files.m_context, file_path( ).c_str( ) );
			m_open      = m_recording;

			return m_recording;
		}

		// a savestate load took the open file back to an earlier tick.
		void rewind( ) {
			m_files.m_rewound( m_files.m_context );
		}

		// a variable is set while a demo listens.
		void set_variable( const char* name, const char* value ) {
			m_listener( m_listener_context, name, value );
		}

		// the recording's file for this level, as the engine has it on disk while it writes.
		std::string file_path( ) const {
			return m_name + ( m_file > 1 ? "_" + std::to_string( m_file ) : "" ) + ".dem";
		}

		// -- the recording --

		std::string                m_name;   // as the client started it
		std::vector< std::string > m_names;  // every recording's, in order
		bool                       m_recording{ };
		int                        m_starts{ };
		int                        m_stops{ };
		int                        m_continued{ };  // files closed with the recording going on

		// -- its file --

		std::vector< std::uint8_t > m_start{ demo_bytes( "sp_a1_intro3", 60 ) };  // what each begins with
		std::vector< std::uint8_t > m_bytes;
		std::int32_t                m_tick{ };
		bool                        m_takes{ true };  // false: its first tick is still to come, or a load winds it down
		bool                        m_refuses{ };     // the engine doesn't take a write
		std::size_t                 m_writes{ };
		bool                        m_variables{ true };  // false: every variable is at its default
		bool                        m_lists{ true };      // false: the game's variables can't be listed

		std::vector< demos::stamp::MessageWriter > m_after_next;  // these follow the next message in the file

		// -- who hears of it --

		DemoRecorderData::file_listener_t m_files{ };
		DemoRecorderData::variable_fn_t   m_listener{ };
		void*                             m_listener_context{ };

	private:
		// the engine makes no folder.
		bool can_open( ) const {
			std::error_code error;
			return std::filesystem::is_directory( std::filesystem::u8path( file_path( ) ).parent_path( ), error );
		}

		FakeGame& m_game;
		int       m_file{ };
		bool      m_open{ };   // the file is there
		bool      m_ready{ };  // and the full update was
	};
}

#pragma once

#include "files.h"

#include <sqlite3.h>

#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>
#include <system_error>

// what every test area shares: a temporary folder and the checked-in fixtures.
// files are read and written with util/files.h, like the client does.
namespace p2sr::tests {
	// a fresh folder under the system temp directory, removed with everything
	// in it when the test ends. the name is unique per process and call, so
	// parallel runs and repeated tests never share one.
	class TempFolder {
	public:
		~TempFolder( ) {
			std::error_code error;
			std::filesystem::remove_all( m_path, error );
		}

		explicit TempFolder( const char* name ) {
			static std::atomic_uint counter{ };
			std::error_code         error;
			const auto              stamp = std::chrono::steady_clock::now( ).time_since_epoch( ).count( );
			m_path                        = std::filesystem::temp_directory_path( error ) /
			         ( "p2sr_test_" + std::string{ name } + "_" + std::to_string( stamp ) + "_" +
			           std::to_string( ++counter ) );
			std::filesystem::create_directories( m_path, error );
			m_text = m_path.u8string( );
		}

		TempFolder( const TempFolder& )            = delete;
		TempFolder& operator=( const TempFolder& ) = delete;

		// the folder as UTF-8, what the client's APIs take.
		const char* path( ) const noexcept {
			return m_text.c_str( );
		}

		// a path inside the folder, as UTF-8; name may hold '/'.
		std::string file( const char* name ) const {
			return m_text + "/" + name;
		}

		// the files whose name starts with prefix.
		std::size_t count( const char* prefix ) const {
			std::size_t     found{ };
			std::error_code error;

			for( const std::filesystem::directory_entry& entry :
			     std::filesystem::directory_iterator{ m_path, error } ) {
				if( entry.path( ).filename( ).u8string( ).rfind( prefix, 0 ) == 0 )
					++found;
			}

			return found;
		}

	private:
		std::filesystem::path m_path;
		std::string           m_text;
	};

	// the whole path of a checked-in file under tests/, e.g. "fixtures/leaderboard/maps.json". __FILE__ is a relative
	// one where ccache calls the compiler, and RmlUi can't follow such a path to the files a page links.
	inline std::string fixture_path( const char* name ) {
		return std::filesystem::absolute( std::filesystem::path{ __FILE__ }.parent_path( ) / name ).u8string( );
	}

	// a map file with only an entity lump (and no brush models), as demos::read_map_io reads one.
	inline std::string map_text( const std::string& entities ) {
		std::uint32_t header[ 2 + 64 * 4 ]{ };
		header[ 0 ] = 0x50534256u;  // "VBSP"
		header[ 1 ] = 21;
		header[ 2 ] = sizeof( header );
		header[ 3 ] = static_cast< std::uint32_t >( entities.size( ) );

		return std::string( reinterpret_cast< const char* >( header ), sizeof( header ) ) + entities;
	}

	// a file's contents; empty when it is missing.
	inline std::string read_text( const std::string& path ) {
		std::string text;
		read_file( path, text );

		return text;
	}

	// the first column of the first row of a query on the store's file,
	// read beside the open store; -1 when it fails.
	inline std::int64_t query_number( const std::string& path, const char* sql ) {
		sqlite3*      database{ };
		sqlite3_stmt* statement{ };
		std::int64_t  value = -1;

		if( sqlite3_open_v2( path.c_str( ), &database, SQLITE_OPEN_READONLY, nullptr ) == SQLITE_OK &&
		    sqlite3_prepare_v2( database, sql, -1, &statement, nullptr ) == SQLITE_OK &&
		    sqlite3_step( statement ) == SQLITE_ROW )
			value = sqlite3_column_int64( statement, 0 );

		sqlite3_finalize( statement );
		sqlite3_close_v2( database );

		return value;
	}

	// true when text is expected; prints both when it isn't.
	inline bool text_is( const char* text, const char* expected ) {
		if( std::strcmp( text, expected ) == 0 )
			return true;

		std::printf( "  got \"%s\", expected \"%s\"\n", text, expected );
		return false;
	}

	// counts an event's calls.
	struct counter_t {
		int          m_calls{ };
		std::int32_t m_last_tick{ };
	};

	// checks that all run, and are only then judged.
	struct checks_t {
		bool m_passed{ true };

		void operator( )( bool value ) {
			m_passed = m_passed && value;
		}
	};
}

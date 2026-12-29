#pragma once

#include "bspfile.h"
#include "events.h"
#include "files.h"
#include "folders.h"
#include "http.h"
#include "store.h"
#include "text.h"
#include "world/world_view.h"

#include <sqlite3.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>
#include <system_error>
#include <vector>

// what every test area shares: temporary folders, the checked-in fixtures, and the fakes more than one area needs.
// files are read and written with util/files.h, like the client does.
namespace p2sr::tests {
	// ---- folders and files ----

	// the names of the files and folders in one, in order; empty when it can't be read.
	inline std::vector< std::string > names_in( const std::filesystem::path& folder ) {
		std::vector< std::string > names;
		std::error_code            error;

		for( std::filesystem::directory_iterator entry{ folder, error }, end; !error && entry != end;
		     entry.increment( error ) )
			names.push_back( path_text( entry->path( ).filename( ) ) );

		std::sort( names.begin( ), names.end( ) );

		return names;
	}

	// the files in a folder and the folders below it, in order, each as its path from there with '/'.
	inline std::vector< std::string > files_below( const std::filesystem::path& folder ) {
		std::vector< std::string > files;
		std::error_code            error;

		for( std::filesystem::recursive_directory_iterator entry{ folder, error }, end; !error && entry != end;
		     entry.increment( error ) ) {
			std::error_code unreadable;
			if( entry->is_regular_file( unreadable ) )
				files.push_back( path_text( entry->path( ).lexically_relative( folder ) ) );
		}

		std::sort( files.begin( ), files.end( ) );

		return files;
	}

	// writes a file, with the folders it is in.
	inline bool put_file( const std::string& path, const std::string& text ) {
		std::error_code error;
		std::filesystem::create_directories( std::filesystem::u8path( path ).parent_path( ), error );

		return write_file( path, text );
	}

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
			std::size_t found{ };

			for( const std::string& name : names_in( m_path ) )
				found += name.rfind( prefix, 0 ) == 0;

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
		sdk::BSPHeader_t header{ };
		header.ident      = sdk::IDBSPHEADER;
		header.m_nVersion = sdk::BSPVERSION;

		sdk::lump_t& lump = header.lumps[ sdk::LUMP_ENTITIES ];
		lump.fileofs      = sizeof( header );
		lump.filelen      = static_cast< std::uint32_t >( entities.size( ) );

		return std::string( reinterpret_cast< const char* >( &header ), sizeof( header ) ) + entities;
	}

	// a file's contents; empty when it is missing.
	inline std::string read_text( const std::string& path ) {
		std::string text;
		read_file( path, text );

		return text;
	}

	// adds a 16-bit number, low byte first.
	inline void put16( std::string& out, std::uint32_t value ) {
		out += static_cast< char >( value & 0xFF );
		out += static_cast< char >( ( value >> 8 ) & 0xFF );
	}

	inline void put32( std::string& out, std::uint32_t value ) {
		put16( out, value & 0xFFFF );
		put16( out, value >> 16 );
	}

	// ---- the store ----

	// the clock of a store in a test: always the same time.
	inline std::int64_t fixed_clock( ) {
		return 1700000000;
	}

	// waits until every queued write has landed, as cached_response does.
	inline void flush( const Store& store ) {
		std::string  body;
		std::int64_t fetched_at{ };
		store.cached_response( "flush", body, fetched_at );
	}

	// a demo in the store's index.
	inline void index_demo( Store& store, const std::string& file, const char* map, std::int32_t ticks,
	                        std::int64_t recorded_at, bool pb ) {
		demo_t demo{ };
		copy_text( demo.m_file, file );
		copy_text( demo.m_map, map );
		demo.m_ticks       = ticks;
		demo.m_recorded_at = recorded_at;
		demo.m_pb          = pb;
		store.record_demo( demo );
	}

	// runs the statements on the store's file, which is created when missing.
	inline bool exec_sql( const std::string& path, const char* sql ) {
		sqlite3*   database{ };
		const bool done = sqlite3_open_v2( path.c_str( ), &database, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE,
		                                   nullptr ) == SQLITE_OK &&
		                  sqlite3_exec( database, sql, nullptr, nullptr, nullptr ) == SQLITE_OK;
		sqlite3_close_v2( database );

		return done;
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

	// ---- checks ----

	// whether two values are the same to within margin.
	inline bool near_to( float a, float b, float margin = 0.01f ) {
		return std::fabs( a - b ) <= margin;
	}

	// true when text is expected; prints both when it isn't.
	inline bool text_is( const char* text, const char* expected ) {
		if( std::strcmp( text, expected ) == 0 )
			return true;

		std::printf( "  got \"%s\", expected \"%s\"\n", text, expected );
		return false;
	}

	// ---- fakes ----

	// keeps what a command, a log or a report prints in the text context points at, a line each.
	inline void append_line( void* context, const char* line ) {
		*static_cast< std::string* >( context ) += std::string( line ) + "\n";
	}

	// takes a console command, and adds it to the text context points at.
	inline bool log_command( void* context, const char* command ) {
		*static_cast< std::string* >( context ) += command;
		return true;
	}

	// takes a console command that nobody looks at.
	inline bool accept_command( void*, const char* ) {
		return true;
	}

	// a clipboard of the tests' own.
	inline std::string g_clipboard;

	inline bool fake_copy( const char* text ) {
		g_clipboard = text ? text : "";
		return true;
	}

	inline bool fake_paste( std::string& text ) {
		text = g_clipboard;
		return !text.empty( );
	}

	// a server that can't be reached.
	inline os::http_response_t offline_fetch( void*, const os::http_request_t& ) {
		os::http_response_t response;
		response.m_status = os::http_status_t::network_error;

		return response;
	}

	// the name Steam gave the workshop map 11.
	inline std::string relay_name( void*, const char* map ) {
		return std::strcmp( map, "workshop/11/relay" ) == 0 ? "Laser Relay" : "";
	}

	// one frame with the game in that state.
	inline void step_frame( Events& events, const game_state_t& state ) {
		events.dispatch( frame_event_t{ 0, 0.0f, &state } );
	}

	// a camera at (10, 20, 30) looking along +x, 90 degrees wide, near 4 and far 4096: Source's view axes (x forward,
	// y left, z up) to the device's (x right, y up), then the perspective.
	inline view_matrix_t camera( ) {
		const float near_plane = 4.0f, far_plane = 4096.0f;
		const float a = far_plane / ( far_plane - near_plane ),
		            b = -near_plane * far_plane / ( far_plane - near_plane );

		// rows: right = -y, up = z, depth = x; translated by -camera.
		return { { { 0, -1, 0, 20 }, { 0, 0, 1, -30 }, { a, 0, 0, -10 * a + b }, { 1, 0, 0, -10 } } };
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

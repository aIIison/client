#include "demos.h"

#include "demo_files/demo_reader.h"
#include "files.h"

#include <algorithm>
#include <cstring>
#include <filesystem>
#include <fstream>

// what a demo file says before its frames, and how long it plays.
namespace p2sr::demos {
	namespace {
		namespace fs = std::filesystem;
	}

	bool read_demo( const std::string& path, std::string& bytes ) {
		return read_file( path, bytes, max_demo_size );
	}

	bool parse_header( const std::uint8_t* bytes, std::size_t size, demo_header_t& header ) noexcept {
		if( !bytes || size < header_size || std::memcmp( bytes, demo_magic, sizeof( demo_magic ) ) != 0 )
			return false;

		reader_t reader{ bytes, size, sizeof( demo_magic ) };

		if( !reader.read( header.m_demo_protocol ) || !reader.read( header.m_network_protocol ) )
			return false;

		if( !reader.read_string( header.m_server ) || !reader.read_string( header.m_client ) )
			return false;

		if( !reader.read_string( header.m_map ) || !reader.read_string( header.m_game_directory ) )
			return false;

		if( !reader.read( header.m_playback_time ) || !reader.read( header.m_ticks ) )
			return false;

		return reader.read( header.m_frames ) && reader.read( header.m_signon_length );
	}

	bool read_header( const std::string& path, demo_header_t& header ) {
		std::ifstream file( fs::u8path( path ), std::ios::binary );
		std::uint8_t  bytes[ header_size ]{ };

		if( !file.read( reinterpret_cast< char* >( bytes ), sizeof( bytes ) ) )
			return false;

		return parse_header( bytes, sizeof( bytes ), header );
	}

	namespace {
		// does the frame run this console command?
		bool runs( const frame_t& frame, const char* command ) noexcept {
			const std::size_t length = std::strlen( command );

			return frame.m_command == command_console && frame.m_body_size >= length &&
			       std::memcmp( frame.m_body, command, length ) == 0;
		}

		// how far a demo's frames go.
		struct played_ticks_t {
			std::int32_t m_last;
			std::int32_t m_paused_at{ -1 };  // the tick it is paused since, or -1

			// always true: every frame is looked at.
			bool take( const frame_t& frame ) noexcept {
				m_last = std::max( m_last, frame.m_tick );

				if( runs( frame, "setpause" ) && m_paused_at < 0 )
					m_paused_at = frame.m_tick;
				else if( runs( frame, "unpause" ) )
					m_paused_at = -1;

				return true;
			}
		};
	}

	std::int32_t playback_ticks( const std::string& path ) {
		std::string bytes;

		if( !read_demo( path, bytes ) )
			return 0;

		const auto*   data = reinterpret_cast< const std::uint8_t* >( bytes.data( ) );
		demo_header_t header{ };

		if( !parse_header( data, bytes.size( ), header ) )
			return 0;

		// only frames after the sign-on count: those carry the clock of the level or save the recording came from.
		const auto        signon = static_cast< std::size_t >( std::max( header.m_signon_length, 0 ) );
		const std::size_t start  = std::min( header_size + signon, bytes.size( ) );

		// a demo that ended on a map change counts its stop on the next map's clock (negative in sar_autorecord's
		// fullgame demos), so the frames say more than the header.
		played_ticks_t played{ std::max( header.m_ticks, 0 ) };
		walk_frames( data, bytes.size( ), start, false,
		             [ & ]( const frame_t& frame ) { return played.take( frame ); } );

		return played.m_paused_at >= 0 ? played.m_paused_at : played.m_last;
	}
}

#include "demos.h"

#include "demo_files/demo_reader.h"
#include "files.h"

#include <algorithm>
#include <cstring>
#include <string>

// what a demo file says before its frames, and how long it plays.
namespace p2sr::demos {
	bool read_demo( const std::string& path, std::string& bytes ) {
		return read_file( path, bytes, max_demo_size );
	}

	bool parse_header( const std::uint8_t* bytes, std::size_t size, sdk::demoheader_t& header ) noexcept {
		if( !bytes || size < sizeof( header ) )
			return false;

		if( std::memcmp( bytes, sdk::DEMO_HEADER_ID, sizeof( sdk::DEMO_HEADER_ID ) ) != 0 )
			return false;

		std::memcpy( &header, bytes, sizeof( header ) );

		// every name has to end inside its place.
		for( const char* name : { header.servername, header.clientname, header.mapname, header.gamedirectory } ) {
			if( !std::memchr( name, '\0', sdk::MAX_OSPATH ) )
				return false;
		}

		return true;
	}

	bool read_header( const std::string& path, sdk::demoheader_t& header ) {
		std::string bytes;
		if( !read_file_part( path, 0, sizeof( sdk::demoheader_t ), bytes ) )
			return false;

		// a shorter file is refused there.
		return parse_header( reinterpret_cast< const std::uint8_t* >( bytes.data( ) ), bytes.size( ), header );
	}

	namespace {
		// does the frame run this console command?
		bool runs( const frame_t& frame, const char* command ) noexcept {
			const std::size_t length = std::strlen( command );

			return frame.m_command == sdk::dem_consolecmd && frame.m_body_size >= length &&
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

		const auto*       data = reinterpret_cast< const std::uint8_t* >( bytes.data( ) );
		sdk::demoheader_t header{ };

		if( !parse_header( data, bytes.size( ), header ) )
			return 0;

		// only frames after the sign-on count: those carry the clock of the level or save the recording came from.
		const auto        signon = static_cast< std::size_t >( std::max( header.signonlength, 0 ) );
		const std::size_t start  = std::min( sizeof( sdk::demoheader_t ) + signon, bytes.size( ) );

		// a demo that ended on a map change counts its stop on the next map's clock (negative in sar_autorecord's
		// fullgame demos), so the frames say more than the header.
		played_ticks_t played{ std::max( header.playback_ticks, 0 ) };
		walk_frames( data, bytes.size( ), start, false,
		             [ & ]( const frame_t& frame ) { return played.take( frame ); } );

		return played.m_paused_at >= 0 ? played.m_paused_at : played.m_last;
	}
}

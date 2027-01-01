#include "cache.h"

#include "demo_files/demo_robot_track.h"
#include "demos/demos.h"
#include "files.h"
#include "folders.h"
#include "fullgame/run_fetcher.h"
#include "text.h"

#include <chrono>
#include <cstring>
#include <filesystem>
#include <system_error>

// the partner has its own copy of the chosen pairs. watching the full run can replace the board's folder.
namespace p2sr::partner_sets {
	namespace {
		namespace fs = std::filesystem;

		bool demo_name( const std::string& name ) {
			if( !run_demos::extension_is( name, ".dem" ) || name.front( ) == '.' )
				return false;

			for( const char letter : name ) {
				if( !letter || ( !letter_or_digit( letter ) && !std::strchr( "._-() ", letter ) ) )
					return false;
			}

			return true;
		}

		// a link in place of either folder must never take a write out of user data.
		bool child_folder( const fs::path& path ) {
			std::error_code error;
			fs::create_directory( path, error );
			if( error || !fs::is_directory( fs::symlink_status( path, error ) ) )
				return false;

			const fs::path parent = fs::canonical( path.parent_path( ), error );
			if( error )
				return false;

			const fs::path actual = fs::canonical( path, error );
			return !error && actual == parent / path.filename( );
		}

		bool matches( const std::string& path, const segment_t& segment, robot_t robot ) {
			std::error_code error;
			std::string     bytes;
			if( !fs::is_regular_file( fs::symlink_status( fs::u8path( path ), error ) ) ||
			    !demos::read_demo( path, bytes ) )
				return false;

			const auto*       data = reinterpret_cast< const std::uint8_t* >( bytes.data( ) );
			sdk::demoheader_t header{ };
			return demos::parse_header( data, bytes.size( ), header ) && segment.m_map == header.mapname &&
			       demos::recording_robot( data, bytes.size( ) ).m_robot == robot;
		}
	}

	bool valid_segment( const segment_t& segment ) {
		return !segment.m_map.empty( ) && segment.m_visit >= 0 && segment.m_visit <= 6 &&
		       segment.m_run_id.find( '\0' ) == std::string::npos && speedrun::valid_id( segment.m_run_id.c_str( ) ) &&
		       demo_name( segment.m_blue ) && demo_name( segment.m_orange ) && segment.m_blue != segment.m_orange;
	}

	std::string cache_folder( const std::string& user_data ) {
		const auto path = fs::u8path( user_data ) / "partner_sets";
		return child_folder( path ) ? path_text( path ) : std::string{ };
	}

	bool cached_pair( const std::string& folder, const segment_t& segment ) {
		return !folder.empty( ) && child_folder( fs::u8path( folder ) / segment.m_run_id ) &&
		       matches( folder + "/" + segment.m_run_id + "/" + segment.m_blue, segment, robot_t::blue ) &&
		       matches( folder + "/" + segment.m_run_id + "/" + segment.m_orange, segment, robot_t::orange );
	}

	// fetch replaces its destination. give it a fresh directory even after an interrupted download, and apart from the
	// run that downloads beside it.
	DownloadFolder::DownloadFolder( const std::string& folder, const std::string& run_id ) {
		if( folder.empty( ) )
			return;

		const auto      stamp = std::chrono::steady_clock::now( ).time_since_epoch( ).count( );
		const auto      path  = fs::u8path( folder ) / ( "fetch-" + run_id + "-" + std::to_string( stamp ) );
		std::error_code error;
		if( fs::create_directory( path, error ) )
			m_path = path_text( path );
	}

	DownloadFolder::~DownloadFolder( ) {
		if( m_path.empty( ) )
			return;

		for( const auto& demo : m_result.m_demos )
			remove_file( demo.m_path );

		// only empty folders go.
		if( !m_result.m_folder.empty( ) )
			remove_file( m_result.m_folder );

		remove_file( m_path + "/run_demos" );
		remove_file( m_path );
	}

	bool DownloadFolder::keep( const std::string& folder, const segment_t& segment, robot_t robot ) const {
		const std::string& name = robot == robot_t::blue ? segment.m_blue : segment.m_orange;
		const fs::path     path = fs::u8path( folder ) / segment.m_run_id;
		if( !child_folder( path ) )
			return false;

		const std::string target = path_text( path / name );
		if( matches( target, segment, robot ) )
			return true;

		for( const auto& demo : m_result.m_demos ) {
			if( demo.m_name != name || demo.m_map != segment.m_map || demo.m_robot != robot )
				continue;

			// never replace a file someone put there.
			std::error_code error;
			return fs::copy_file( fs::u8path( demo.m_path ), fs::u8path( target ), error );
		}

		return false;
	}
}

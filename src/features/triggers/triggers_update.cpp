#include "files.h"
#include "json.h"
#include "triggers.h"

#include <filesystem>
#include <system_error>

// the online half of the base set: newer portal2-mtriggers commits, fetched
// from GitHub on the base installer's worker (docs/triggers.md). Asking
// GitHub, the daily interval and replacing base/ are util/upstream.h's.
namespace p2sr::triggers {
	namespace {
		namespace fs = std::filesystem;

		// more category files than upstream will ever have; a tree beyond this is refused.
		constexpr std::size_t max_files{ 2000 };

		// the latest commit's category files into staging, converted into
		// fresh; false with the reason.
		bool download( const base_update_options_t& options, const upstream_commit_t& latest,
		               const std::string& staging, const std::string& fresh, std::string& problem ) {
			std::string   text;
			json::value_t tree;

			if( !upstream::fetch( options,
			                      upstream::api_url( base_upstream, "git/trees/" + latest.m_commit + "?recursive=1" ),
			                      text, problem ) )
				return false;

			if( !json::parse( text.data( ), text.size( ), tree ) || json::boolean( tree, "truncated" ) ||
			    !json::member( tree, "tree" ) ) {
				problem = "GitHub's file list for " + latest.m_commit.substr( 0, 7 ) + " is incomplete or unreadable";
				return false;
			}

			std::size_t files = 0;

			for( const json::value_t& entry : json::member( tree, "tree" )->m_items ) {
				const std::string path = json::text( entry, "path" );
				if( json::text( entry, "type" ) != "blob" || fs::u8path( path ).extension( ) != ".cfg" ||
				    fs::u8path( path ).filename( ) == "mtriggers.cfg" )
					continue;

				if( !upstream::safe_path( path ) || ++files > max_files ) {
					problem = "upstream lists a file the client won't download (" + path + ")";
					return false;
				}

				if( upstream::cancelled( options ) ) {
					problem = "cancelled";
					return false;
				}

				std::string body;

				if( !upstream::fetch( options, upstream::raw_url( base_upstream, latest.m_commit, path ), body,
				                      problem ) )
					return false;

				const fs::path  target = fs::u8path( staging ) / fs::u8path( path );
				std::error_code error_code;
				fs::create_directories( target.parent_path( ), error_code );

				if( !write_file( target.u8string( ), body ) ) {
					problem = "can't write " + target.u8string( );
					return false;
				}
			}

			if( !files ) {
				problem = "upstream " + latest.m_commit.substr( 0, 7 ) + " has no category files";
				return false;
			}

			std::vector< trigger_set_t > sets;
			std::string                  error;

			if( !import_upstream( staging.c_str( ), latest.m_commit.c_str( ), sets, error ) ) {
				problem = "upstream " + latest.m_commit.substr( 0, 7 ) + " doesn't convert: " + error;
				return false;
			}

			std::error_code error_code;
			fs::create_directories( fs::u8path( fresh ), error_code );

			if( !write_base( sets, latest, fresh, error ) ) {
				problem = error;
				return false;
			}

			return true;
		}
	}

	bool update_base( const char* user_data, const base_update_options_t& options, base_update_t& result ) {
		return upstream::update( ( fs::u8path( user_data ? user_data : "" ) / "triggers" ).u8string( ), base_upstream,
		                         &download, options, result );
	}
}

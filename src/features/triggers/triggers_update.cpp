#include "files.h"
#include "json.h"
#include "triggers.h"

#include <filesystem>
#include <system_error>

// the online half of the base set: newer portal2-mtriggers commits, fetched from GitHub on
// the base installer's worker (docs/triggers.md). What every upstream shares is in util/upstream.h.
namespace p2sr::triggers {
	namespace {
		namespace fs = std::filesystem;

		// more category files than upstream will ever have; a tree beyond this is refused.
		constexpr std::size_t max_files{ 2000 };

		// a category's cfg; the mtriggers.cfg files only exec the others.
		bool category_file( const json::value_t& entry, const fs::path& path ) {
			return json::text( entry, "type" ) == "blob" && path.extension( ) == ".cfg" &&
			       path.filename( ) != "mtriggers.cfg";
		}

		// one file of the commit into staging.
		bool download_file( const base_update_options_t& options, const upstream_commit_t& latest,
		                    const std::string& path, const std::string& staging, std::string& problem ) {
			std::string       body;
			const std::string url = upstream::raw_url( base_upstream, latest.m_commit, path );
			if( !upstream::fetch( options, url, body, problem ) )
				return false;

			const fs::path  target = fs::u8path( staging ) / fs::u8path( path );
			std::error_code error_code;
			fs::create_directories( target.parent_path( ), error_code );

			if( !write_file( target.u8string( ), body ) ) {
				problem = "can't write " + target.u8string( );
				return false;
			}

			return true;
		}

		// the latest commit's category files into staging, converted into
		// fresh; false with the reason.
		bool download( const base_update_options_t& options, const upstream_commit_t& latest,
		               const std::string& staging, const std::string& fresh, std::string& problem ) {
			const std::string commit = latest.m_commit.substr( 0, 7 );
			const std::string url    = upstream::api_url( base_upstream, "git/trees/" + latest.m_commit + "?recursive=1" );

			// ask which files the commit has.
			std::string text;
			if( !upstream::fetch( options, url, text, problem ) )
				return false;

			json::value_t tree;
			if( !json::parse( text.data( ), text.size( ), tree ) || json::boolean( tree, "truncated" ) ||
			    !json::member( tree, "tree" ) ) {
				problem = "GitHub's file list for " + commit + " is incomplete or unreadable";
				return false;
			}

			// download its category files.
			std::size_t files = 0;

			for( const json::value_t& entry : json::member( tree, "tree" )->m_items ) {
				const std::string path = json::text( entry, "path" );
				if( !category_file( entry, fs::u8path( path ) ) )
					continue;

				if( !upstream::safe_path( path ) || ++files > max_files ) {
					problem = "upstream lists a file the client won't download (" + path + ")";
					return false;
				}

				if( upstream::cancelled( options ) ) {
					problem = "cancelled";
					return false;
				}

				if( !download_file( options, latest, path, staging, problem ) )
					return false;
			}

			if( !files ) {
				problem = "upstream " + commit + " has no category files";
				return false;
			}

			// convert them to our format.
			std::vector< trigger_set_t > sets;
			std::string                  error;

			if( !import_upstream( staging.c_str( ), latest.m_commit.c_str( ), sets, error ) ) {
				problem = "upstream " + commit + " doesn't convert: " + error;
				return false;
			}

			// and write the new base set.
			std::error_code error_code;
			fs::create_directories( fs::u8path( fresh ), error_code );

			return write_base( sets, latest, fresh, problem );
		}
	}

	bool update_base( const char* user_data, const base_update_options_t& options, base_update_t& result ) {
		const fs::path folder = fs::u8path( user_data ? user_data : "" ) / "triggers";
		return upstream::update( folder.u8string( ), base_upstream, &download, options, result );
	}
}

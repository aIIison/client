#include "files.h"
#include "json.h"
#include "triggers.h"

#include <cstdio>
#include <filesystem>
#include <system_error>

// the online half of the base set: newer portal2-mtriggers commits, fetched
// from GitHub on the base installer's worker (docs/triggers.md).
namespace p2sr::triggers {
	namespace {
		namespace fs = std::filesystem;

		constexpr const char* api_root{ "https://api.github.com/repos/" };
		constexpr const char* raw_root{ "https://raw.githubusercontent.com/" };

		// connecting, and the longest stall of a transfer.
		constexpr std::uint32_t request_timeout_ms{ 15000 };

		// far more than a category file, the commit or the tree answer needs.
		constexpr std::size_t max_body{ 4 * 1024 * 1024 };

		// more category files than upstream will ever have; a tree beyond this is refused.
		constexpr std::size_t max_files{ 2000 };

		struct body_t {
			std::string m_text;
			bool        m_too_big{ };
		};

		bool append_body( void* context, const void* data, std::size_t size ) {
			auto* body = static_cast< body_t* >( context );
			if( body->m_text.size( ) + size > max_body ) {
				body->m_too_big = true;
				return false;
			}
			body->m_text.append( static_cast< const char* >( data ), size );

			return true;
		}

		// one GET into body; false with the reason when it didn't end in a 2xx.
		bool fetch( const base_update_options_t& options, const std::string& url, std::string& body, std::string& problem ) {
			body_t             received;
			os::http_request_t request{ };
			request.m_url          = url.c_str( );
			request.m_user_agent   = options.m_user_agent ? options.m_user_agent : "";
			request.m_timeout_ms   = request_timeout_ms;
			request.m_sink         = append_body;
			request.m_sink_context = &received;
			request.m_cancel       = options.m_cancel;

			const os::http_response_t response = options.m_fetch ? options.m_fetch( options.m_fetch_context, request ) : os::http_get( request );
			if( received.m_too_big ) {
				problem = url + ": the answer is too large";
				return false;
			}
			if( response.m_status != os::http_status_t::ok ) {
				problem = url + ": " + os::http_status_name( response.m_status ) + ( response.m_code ? " " + std::to_string( response.m_code ) : std::string{ } );
				return false;
			}

			body = std::move( received.m_text );
			return true;
		}

		bool cancelled( const base_update_options_t& options ) noexcept {
			return options.m_cancel && options.m_cancel->load( std::memory_order_relaxed );
		}

		// "2025-05-27T11:56:07Z" (GitHub's UTC dates) in unix seconds; 0 when it isn't one.
		std::int64_t parse_utc( const std::string& text ) {
			// the digits at [ at, at + count ) as a number; -1 when any isn't a digit.
			const auto number = [ &text ]( std::size_t at, std::size_t count ) {
				int value = 0;
				for( std::size_t index = at; index < at + count; ++index ) {
					if( text[ index ] < '0' || text[ index ] > '9' )
						return -1;
					value = value * 10 + ( text[ index ] - '0' );
				}
				return value;
			};
			if( text.size( ) != 20 || text[ 4 ] != '-' || text[ 7 ] != '-' || text[ 10 ] != 'T' || text[ 13 ] != ':' || text[ 16 ] != ':' || text[ 19 ] != 'Z' )
				return 0;

			const int year = number( 0, 4 ), month = number( 5, 2 ), day = number( 8, 2 ), hour = number( 11, 2 ), minute = number( 14, 2 ), second = number( 17, 2 );
			if( year < 1970 || month < 1 || month > 12 || day < 1 || day > 31 || hour < 0 || hour > 23 || minute < 0 || minute > 59 || second < 0 || second > 60 )
				return 0;

			// days since 1970-01-01 in the proleptic Gregorian calendar.
			const int          shifted = year - ( month <= 2 ? 1 : 0 );
			const int          era     = ( shifted >= 0 ? shifted : shifted - 399 ) / 400;
			const int          of_era  = shifted - era * 400;
			const int          of_year = ( 153 * ( month + ( month > 2 ? -3 : 9 ) ) + 2 ) / 5 + day - 1;
			const int          of_400  = of_era * 365 + of_era / 4 - of_era / 100 + of_year;
			const std::int64_t days    = static_cast< std::int64_t >( era ) * 146097 + of_400 - 719468;

			return days * 86400 + hour * 3600 + minute * 60 + second;
		}

		// a tree path the client will write under its staging folder: plain
		// names only, so nothing lands outside it.
		bool safe_path( const std::string& path ) {
			if( path.empty( ) || path.front( ) == '/' || path.find( ".." ) != std::string::npos )
				return false;
			for( const char character : path ) {
				const bool plain = ( character >= 'a' && character <= 'z' ) || ( character >= 'A' && character <= 'Z' ) || ( character >= '0' && character <= '9' ) ||
				                   character == '_' || character == '-' || character == '.' || character == '/';
				if( !plain )
					return false;
			}

			return true;
		}

		std::int64_t last_check( const fs::path& state ) {
			std::string   text;
			json::value_t root;
			if( !read_file( state.u8string( ), text ) || !json::parse( text.data( ), text.size( ), root ) )
				return 0;

			return json::integer( root, "checked_at" );
		}

		void remove_folder( const fs::path& folder ) {
			std::error_code error_code;
			fs::remove_all( folder, error_code );
		}

		// the latest commit's category files into staging, converted into
		// fresh; false with the reason.
		bool download( const base_update_options_t& options, const upstream_commit_t& latest, const fs::path& staging, const fs::path& fresh, std::string& problem ) {
			std::string   text;
			json::value_t tree;
			if( !fetch( options, std::string{ api_root } + base_upstream + "/git/trees/" + latest.m_commit + "?recursive=1", text, problem ) )
				return false;
			if( !json::parse( text.data( ), text.size( ), tree ) || json::boolean( tree, "truncated" ) || !json::member( tree, "tree" ) ) {
				problem = "GitHub's file list for " + latest.m_commit.substr( 0, 7 ) + " is incomplete or unreadable";
				return false;
			}

			std::size_t files = 0;
			for( const json::value_t& entry : json::member( tree, "tree" )->m_items ) {
				const std::string path = json::text( entry, "path" );
				if( json::text( entry, "type" ) != "blob" || fs::u8path( path ).extension( ) != ".cfg" || fs::u8path( path ).filename( ) == "mtriggers.cfg" )
					continue;
				if( !safe_path( path ) || ++files > max_files ) {
					problem = "upstream lists a file the client won't download (" + path + ")";
					return false;
				}
				if( cancelled( options ) ) {
					problem = "cancelled";
					return false;
				}

				std::string body;
				if( !fetch( options, std::string{ raw_root } + base_upstream + "/" + latest.m_commit + "/" + path, body, problem ) )
					return false;
				const fs::path  target = staging / fs::u8path( path );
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
			if( !import_upstream( staging.u8string( ).c_str( ), latest.m_commit.c_str( ), sets, error ) ) {
				problem = "upstream " + latest.m_commit.substr( 0, 7 ) + " doesn't convert: " + error;
				return false;
			}
			std::error_code error_code;
			fs::create_directories( fresh, error_code );
			if( !write_base( sets, latest, fresh.u8string( ), error ) ) {
				problem = error;
				return false;
			}

			return true;
		}

		// fresh becomes base; the old base comes back if that fails.
		bool replace( const fs::path& base, const fs::path& fresh, const fs::path& old, std::string& problem ) {
			std::error_code error_code;
			remove_folder( old );
			const bool had_base = fs::exists( base, error_code );
			if( had_base ) {
				fs::rename( base, old, error_code );
				if( error_code ) {
					problem = "can't move " + base.u8string( ) + " aside: " + error_code.message( );
					return false;
				}
			}
			fs::rename( fresh, base, error_code );
			if( error_code ) {
				problem = "can't move the new set into " + base.u8string( ) + ": " + error_code.message( );
				std::error_code restore_error;
				if( had_base )
					fs::rename( old, base, restore_error );
				return false;
			}
			remove_folder( old );

			return true;
		}
	}

	bool update_base( const char* user_data, const base_update_options_t& options, base_update_t& result ) {
		result                  = { };
		const fs::path triggers = fs::u8path( user_data ? user_data : "" ) / "triggers";
		const fs::path base     = triggers / "base";
		const fs::path state    = triggers / "update.json";

		upstream_commit_t installed;
		read_upstream( base.u8string( ), installed );
		result.m_commit = installed.m_commit;

		// at most once a day; a clock set back counts as due.
		const std::int64_t checked_at = last_check( state );
		if( checked_at > 0 && checked_at <= options.m_now && options.m_now - checked_at < base_update_interval )
			return true;

		// the attempt counts as the day's check even when it fails, so a
		// network that's down isn't asked again at every start.
		std::error_code error_code;
		fs::create_directories( triggers, error_code );
		if( !write_file( state.u8string( ), "{ \"checked_at\": " + std::to_string( options.m_now ) + " }\n" ) ) {
			result.m_problem = "can't write " + state.u8string( );
			return false;
		}
		result.m_checked = true;

		std::string   text;
		json::value_t commit;
		if( !fetch( options, std::string{ api_root } + base_upstream + "/commits/HEAD", text, result.m_problem ) )
			return false;
		const json::value_t* details   = json::parse( text.data( ), text.size( ), commit ) ? json::member( commit, "commit" ) : nullptr;
		const json::value_t* committer = details ? json::member( *details, "committer" ) : nullptr;
		upstream_commit_t    latest{ json::text( commit, "sha" ), committer ? parse_utc( json::text( *committer, "date" ) ) : 0 };
		if( !is_commit( latest.m_commit ) || latest.m_committed_at <= 0 ) {
			result.m_problem = "GitHub's answer about the latest upstream commit is unreadable";
			return false;
		}
		if( latest.m_commit == installed.m_commit || latest.m_committed_at <= installed.m_committed_at )
			return true;

		// downloaded and converted beside base/, so a failure leaves base/ whole.
		const fs::path staging = triggers / "base.download";
		const fs::path fresh   = triggers / "base.new";
		remove_folder( staging );
		remove_folder( fresh );
		const bool ok = download( options, latest, staging, fresh, result.m_problem ) && replace( base, fresh, triggers / "base.old", result.m_problem );
		remove_folder( staging );
		remove_folder( fresh );
		if( !ok )
			return false;

		result.m_updated = true;
		result.m_commit  = latest.m_commit;
		return true;
	}
}

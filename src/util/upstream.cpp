#include "upstream.h"

#include "files.h"
#include "http_body.h"
#include "json.h"

#include <algorithm>
#include <filesystem>
#include <system_error>

namespace p2sr::upstream {
	namespace {
		namespace fs = std::filesystem;

		constexpr const char* api_root{ "https://api.github.com/repos/" };
		constexpr const char* raw_root{ "https://raw.githubusercontent.com/" };

		// connecting, and the longest stall of a transfer.
		constexpr std::uint32_t request_timeout_ms{ 15000 };

		// far more than an upstream file, the commit or a tree answer needs.
		constexpr std::size_t max_body{ 4 * 1024 * 1024 };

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

			if( text.size( ) != 20 || text[ 4 ] != '-' || text[ 7 ] != '-' || text[ 10 ] != 'T' || text[ 13 ] != ':' ||
			    text[ 16 ] != ':' || text[ 19 ] != 'Z' )
				return 0;

			const int year = number( 0, 4 ), month = number( 5, 2 ), day = number( 8, 2 ), hour = number( 11, 2 ),
			          minute = number( 14, 2 ), second = number( 17, 2 );
			if( year < 1970 || month < 1 || month > 12 || day < 1 || day > 31 || hour < 0 || hour > 23 || minute < 0 ||
			    minute > 59 || second < 0 || second > 60 )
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
	}

	bool is_commit( const std::string& text ) noexcept {
		return text.size( ) == 40 && std::all_of( text.begin( ), text.end( ), []( char character ) {
			       return ( character >= '0' && character <= '9' ) || ( character >= 'a' && character <= 'f' );
		       } );
	}

	bool read_manifest( const std::string& folder, const char* repo, commit_t& out ) {
		out = { };
		std::string   text;
		json::value_t root;

		if( !read_file( ( fs::u8path( folder ) / manifest_file ).u8string( ), text ) ||
		    !json::parse( text.data( ), text.size( ), root ) || json::text( root, "upstream" ) != ( repo ? repo : "" ) )
			return false;

		commit_t read{ json::text( root, "commit" ), json::integer( root, "committed_at" ) };
		if( !is_commit( read.m_commit ) || read.m_committed_at <= 0 )
			return false;

		out = std::move( read );
		return true;
	}

	std::string write_manifest( const char* repo, const commit_t& commit ) {
		// a repo is owner/name and a commit 40 hex digits, so nothing here needs escaping.
		return std::string{ "{\n  \"version\": 1,\n  \"upstream\": \"" } + ( repo ? repo : "" ) +
		       "\",\n  \"commit\": \"" + commit.m_commit +
		       "\",\n  \"committed_at\": " + std::to_string( commit.m_committed_at ) + "\n}\n";
	}

	bool cancelled( const options_t& options ) noexcept {
		return options.m_cancel && options.m_cancel->load( std::memory_order_relaxed );
	}

	bool fetch( const options_t& options, const std::string& url, std::string& body, std::string& problem ) {
		http_body_t        received{ max_body };
		os::http_request_t request{ };
		request.m_url          = url.c_str( );
		request.m_user_agent   = options.m_user_agent ? options.m_user_agent : "";
		request.m_timeout_ms   = request_timeout_ms;
		request.m_sink         = http_body_sink;
		request.m_sink_context = &received;
		request.m_cancel       = options.m_cancel;

		const os::http_response_t response = options.m_fetch ? options.m_fetch( options.m_fetch_context, request )
		                                                     : os::http_get( request );

		if( received.m_too_big ) {
			problem = url + ": the answer is too large";
			return false;
		}

		if( response.m_status != os::http_status_t::ok ) {
			problem = url + ": " + os::http_status_name( response.m_status ) +
			          ( response.m_code ? " " + std::to_string( response.m_code ) : std::string{ } );

			return false;
		}

		body = std::move( received.m_text );
		return true;
	}

	std::string api_url( const char* repo, const std::string& path ) {
		return std::string{ api_root } + ( repo ? repo : "" ) + "/" + path;
	}

	std::string raw_url( const char* repo, const std::string& commit, const std::string& path ) {
		return std::string{ raw_root } + ( repo ? repo : "" ) + "/" + commit + "/" + path;
	}

	bool safe_path( const std::string& path ) {
		if( path.empty( ) || path.front( ) == '/' || path.find( ".." ) != std::string::npos )
			return false;

		for( const char character : path ) {
			const bool plain = ( character >= 'a' && character <= 'z' ) || ( character >= 'A' && character <= 'Z' ) ||
			                   ( character >= '0' && character <= '9' ) || character == '_' || character == '-' ||
			                   character == '.' || character == '/';
			if( !plain )
				return false;
		}

		return true;
	}

	bool replace_folder( const std::string& target, const std::string& fresh, const std::string& old,
	                     std::string& problem ) {
		const fs::path target_path = fs::u8path( target ), fresh_path = fs::u8path( fresh ),
		               old_path = fs::u8path( old );
		std::error_code error_code;
		remove_folder( old_path );

		const bool had_target = fs::exists( target_path, error_code );
		if( had_target ) {
			fs::rename( target_path, old_path, error_code );

			if( error_code ) {
				problem = "can't move " + target + " aside: " + error_code.message( );
				return false;
			}
		}

		fs::rename( fresh_path, target_path, error_code );

		if( error_code ) {
			problem = "can't move the new set into " + target + ": " + error_code.message( );
			std::error_code restore_error;

			if( had_target )
				fs::rename( old_path, target_path, restore_error );

			return false;
		}

		remove_folder( old_path );

		return true;
	}

	bool update( const std::string& folder, const char* repo, convert_fn_t convert, const options_t& options,
	             result_t& result ) {
		result               = { };
		const fs::path root  = fs::u8path( folder );
		const fs::path base  = root / "base";
		const fs::path state = root / "update.json";

		commit_t installed;
		read_manifest( base.u8string( ), repo, installed );
		result.m_commit = installed.m_commit;

		// at most once a day; a clock set back counts as due.
		const std::int64_t checked_at = last_check( state );
		if( checked_at > 0 && checked_at <= options.m_now && options.m_now - checked_at < update_interval )
			return true;

		// the attempt counts as the day's check even when it fails, so a
		// network that's down isn't asked again at every start.
		std::error_code error_code;
		fs::create_directories( root, error_code );

		if( !write_file( state.u8string( ), "{ \"checked_at\": " + std::to_string( options.m_now ) + " }\n" ) ) {
			result.m_problem = "can't write " + state.u8string( );
			return false;
		}

		result.m_checked = true;

		std::string   text;
		json::value_t commit;

		if( !fetch( options, api_url( repo, "commits/HEAD" ), text, result.m_problem ) )
			return false;

		const json::value_t* details =
		    json::parse( text.data( ), text.size( ), commit ) ? json::member( commit, "commit" ) : nullptr;
		const json::value_t* committer = details ? json::member( *details, "committer" ) : nullptr;

		commit_t latest{ json::text( commit, "sha" ), committer ? parse_utc( json::text( *committer, "date" ) ) : 0 };
		if( !is_commit( latest.m_commit ) || latest.m_committed_at <= 0 ) {
			result.m_problem = "GitHub's answer about the latest upstream commit is unreadable";
			return false;
		}

		if( latest.m_commit == installed.m_commit || latest.m_committed_at <= installed.m_committed_at )
			return true;

		// downloaded and converted beside base/, so a failure leaves base/ whole.
		const fs::path staging = root / "base.download";
		const fs::path fresh   = root / "base.new";
		remove_folder( staging );
		remove_folder( fresh );
		fs::create_directories( staging, error_code );
		const bool ok = convert( options, latest, staging.u8string( ), fresh.u8string( ), result.m_problem ) &&
		                replace_folder( base.u8string( ), fresh.u8string( ), ( root / "base.old" ).u8string( ),
		                                result.m_problem );
		remove_folder( staging );
		remove_folder( fresh );

		if( !ok )
			return false;

		result.m_updated = true;
		result.m_commit  = latest.m_commit;

		return true;
	}

	Installer::~Installer( ) {
		stop( );
	}

	bool Installer::start( install_fn_t install, update_fn_t update_fn, const char* shipped, const char* user_data,
	                       const options_t* update ) {
		if( m_thread.joinable( ) )
			return false;

		m_done.store( false, std::memory_order_relaxed );
		m_cancel.store( false, std::memory_order_relaxed );
		m_shipped       = shipped ? shipped : "";
		m_user_data     = user_data ? user_data : "";
		m_update_result = { };

		m_update_asked = update != nullptr && update_fn != nullptr;
		if( m_update_asked ) {
			m_update              = *update;
			m_user_agent          = update->m_user_agent ? update->m_user_agent : "";
			m_update.m_user_agent = m_user_agent.c_str( );
			m_update.m_cancel     = &m_cancel;
		}

		try {
			m_thread = std::thread( [ this, install, update_fn ] {
				install( m_shipped.c_str( ), m_user_data.c_str( ), m_result );

				if( m_update_asked )
					update_fn( m_user_data.c_str( ), m_update, m_update_result );

				m_done.store( true, std::memory_order_release );
			} );
		} catch( const std::system_error& ) {
			m_result           = { };
			m_result.m_problem = "the base set couldn't be installed: no worker thread";
			m_done.store( true, std::memory_order_release );

			return false;
		}

		return true;
	}

	void Installer::stop( ) {
		m_cancel.store( true, std::memory_order_relaxed );

		if( m_thread.joinable( ) )
			m_thread.join( );
	}
}

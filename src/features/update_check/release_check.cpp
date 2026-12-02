#include "files.h"
#include "http_body.h"
#include "json.h"
#include "shell.h"
#include "update_check.h"

#include <cstring>
#include <filesystem>
#include <vector>

// the worker's half of the update check: versions, GitHub's answer and the
// cached result in user data.
namespace p2sr::update_check {
	namespace {
		namespace fs = std::filesystem;

		// connecting, and the longest stall of the transfer.
		constexpr std::uint32_t request_timeout_ms{ 15000 };

		// a release answer is a few KB, more with long notes.
		constexpr std::size_t max_body{ 1024 * 1024 };

		// digits only, no leading zero but "0" itself, and no overflow.
		bool parse_number( const std::string& text, std::uint32_t& out ) {
			if( text.empty( ) || text.size( ) > 9 || ( text.size( ) > 1 && text[ 0 ] == '0' ) )
				return false;
			out = 0;
			for( const char character : text ) {
				if( character < '0' || character > '9' )
					return false;
				out = out * 10 + static_cast< std::uint32_t >( character - '0' );
			}

			return true;
		}

		bool all_digits( const std::string& text ) {
			if( text.empty( ) )
				return false;
			for( const char character : text ) {
				if( character < '0' || character > '9' )
					return false;
			}

			return true;
		}

		// text split at '.'; empty parts are kept, so "1..2" shows as bad.
		std::vector< std::string > split_dots( const std::string& text ) {
			std::vector< std::string > parts;
			std::size_t                start = 0;
			for( ;; ) {
				const std::size_t dot = text.find( '.', start );
				parts.push_back( text.substr( start, dot == std::string::npos ? std::string::npos : dot - start ) );
				if( dot == std::string::npos )
					return parts;
				start = dot + 1;
			}
		}

		// one pre-release part, semver 11.4.4: digits compare as numbers and
		// come before letters, letters compare as ASCII.
		int compare_part( const std::string& a, const std::string& b ) {
			const bool a_number = all_digits( a ), b_number = all_digits( b );
			if( a_number && b_number ) {
				if( a.size( ) != b.size( ) )
					return a.size( ) < b.size( ) ? -1 : 1;
				return a.compare( b ) < 0 ? -1 : a.compare( b ) > 0 ? 1
				                                                    : 0;
			}
			if( a_number != b_number )
				return a_number ? -1 : 1;

			return a.compare( b ) < 0 ? -1 : a.compare( b ) > 0 ? 1
			                                                    : 0;
		}

		struct cache_t {
			std::int64_t m_checked_at{ };
			bool         m_reached{ };
			std::string  m_latest;
			std::string  m_page;
			std::string  m_problem;
			std::string  m_notified;  // the version the toast was shown for
		};

		std::string cache_path( const char* user_data ) {
			return ( fs::u8path( user_data ? user_data : "" ) / "update_check.json" ).u8string( );
		}

		void read_cache( const std::string& path, cache_t& cache ) {
			std::string   text;
			json::value_t root;
			if( !read_file( path, text ) || !json::parse( text.data( ), text.size( ), root ) )
				return;

			cache.m_checked_at = json::integer( root, "checked_at" );
			cache.m_reached    = json::boolean( root, "reached" );
			cache.m_latest     = json::text( root, "latest" );
			cache.m_page       = json::text( root, "page" );
			cache.m_problem    = json::text( root, "problem" );
			cache.m_notified   = json::text( root, "notified" );
		}

		// a JSON string; the values are versions, URLs and short reasons.
		std::string quoted( const std::string& text ) {
			std::string out{ "\"" };
			for( const char character : text ) {
				if( character == '"' || character == '\\' )
					out += '\\';
				if( static_cast< unsigned char >( character ) >= ' ' )
					out += character;
			}

			return out + "\"";
		}

		bool write_cache( const std::string& path, const cache_t& cache ) {
			return write_file( path, "{\n  \"checked_at\": " + std::to_string( cache.m_checked_at ) + ",\n  \"reached\": " + ( cache.m_reached ? "true" : "false" ) +
			                             ",\n  \"latest\": " + quoted( cache.m_latest ) + ",\n  \"page\": " + quoted( cache.m_page ) +
			                             ",\n  \"problem\": " + quoted( cache.m_problem ) + ",\n  \"notified\": " + quoted( cache.m_notified ) + "\n}\n" );
		}

		// one GET into the cache; false with the reason when it didn't give a
		// readable release.
		bool fetch_release( const check_options_t& options, cache_t& cache ) {
			http_body_t        received{ max_body };
			os::http_request_t request{ };
			request.m_url          = options.m_url ? options.m_url : releases_url;
			request.m_user_agent   = options.m_user_agent ? options.m_user_agent : "";
			request.m_timeout_ms   = request_timeout_ms;
			request.m_sink         = http_body_sink;
			request.m_sink_context = &received;
			request.m_cancel       = options.m_cancel;

			const os::http_response_t response = options.m_fetch ? options.m_fetch( options.m_fetch_context, request ) : os::http_get( request );
			if( received.m_too_big ) {
				cache.m_problem = "the releases answer is too large";
				return false;
			}
			if( response.m_status != os::http_status_t::ok ) {
				cache.m_problem = std::string{ os::http_status_name( response.m_status ) } + ( response.m_code ? " " + std::to_string( response.m_code ) : std::string{ } );
				return false;
			}

			std::string version, page;
			if( !parse_release( received.m_text, version, page ) ) {
				cache.m_problem = "the releases answer has no version";
				return false;
			}
			cache.m_latest  = version;
			cache.m_page    = page;
			cache.m_problem = { };

			return true;
		}
	}

	bool parse_version( const char* text, version_t& out ) {
		out = { };
		if( !text )
			return false;

		std::string rest{ text[ 0 ] == 'v' || text[ 0 ] == 'V' ? text + 1 : text };
		rest                   = rest.substr( 0, rest.find( '+' ) );
		const std::size_t dash = rest.find( '-' );
		if( dash != std::string::npos ) {
			out.m_pre = rest.substr( dash + 1 );
			rest      = rest.substr( 0, dash );
			for( const std::string& part : split_dots( out.m_pre ) ) {
				if( part.empty( ) )
					return false;
				for( const char character : part ) {
					const bool plain = ( character >= '0' && character <= '9' ) || ( character >= 'a' && character <= 'z' ) || ( character >= 'A' && character <= 'Z' ) || character == '-';
					if( !plain )
						return false;
				}
			}
		}

		const std::vector< std::string > core = split_dots( rest );

		return core.size( ) == 3 && parse_number( core[ 0 ], out.m_major ) && parse_number( core[ 1 ], out.m_minor ) && parse_number( core[ 2 ], out.m_patch );
	}

	int compare_versions( const version_t& a, const version_t& b ) {
		if( a.m_major != b.m_major )
			return a.m_major < b.m_major ? -1 : 1;
		if( a.m_minor != b.m_minor )
			return a.m_minor < b.m_minor ? -1 : 1;
		if( a.m_patch != b.m_patch )
			return a.m_patch < b.m_patch ? -1 : 1;

		// a release is newer than any of its pre-releases.
		if( a.m_pre.empty( ) || b.m_pre.empty( ) )
			return a.m_pre.empty( ) == b.m_pre.empty( ) ? 0 : a.m_pre.empty( ) ? 1
			                                                                   : -1;

		const std::vector< std::string > a_parts = split_dots( a.m_pre ), b_parts = split_dots( b.m_pre );
		for( std::size_t index = 0; index < a_parts.size( ) && index < b_parts.size( ); ++index ) {
			if( const int order = compare_part( a_parts[ index ], b_parts[ index ] ) )
				return order;
		}
		if( a_parts.size( ) != b_parts.size( ) )
			return a_parts.size( ) < b_parts.size( ) ? -1 : 1;

		return 0;
	}

	bool is_dev_build( const char* version ) {
		version_t parsed;

		return !parse_version( version, parsed ) || ( parsed.m_major == 0 && parsed.m_minor == 0 && parsed.m_patch == 0 );
	}

	bool parse_release( const std::string& body, std::string& version, std::string& page ) {
		version.clear( );
		page.clear( );
		json::value_t root;
		if( !json::parse( body.data( ), body.size( ), root ) || json::boolean( root, "draft" ) )
			return false;

		const std::string tag = json::text( root, "tag_name" );
		version_t         parsed;
		if( !parse_version( tag.c_str( ), parsed ) )
			return false;

		version                = tag[ 0 ] == 'v' || tag[ 0 ] == 'V' ? tag.substr( 1 ) : tag;
		const std::string link = json::text( root, "html_url" );
		if( std::strncmp( link.c_str( ), "https://", 8 ) == 0 && os::web_url( link.c_str( ) ) )
			page = link;

		return true;
	}

	bool check( const char* user_data, const check_options_t& options, check_result_t& result ) {
		result = { };
		version_t current;
		if( is_dev_build( options.m_current ) || !parse_version( options.m_current, current ) )
			return true;

		const std::string path = cache_path( user_data );
		cache_t           cache;
		read_cache( path, cache );

		// at most once a day; a clock set back counts as due. the attempt
		// counts as the day's check even when it fails, so a network that's
		// down (or a private repo's 404) isn't asked again at every start.
		const bool due = cache.m_checked_at <= 0 || cache.m_checked_at > options.m_now || options.m_now - cache.m_checked_at >= check_interval;
		if( due && !( options.m_cancel && options.m_cancel->load( std::memory_order_relaxed ) ) ) {
			cache.m_reached    = fetch_release( options, cache );
			cache.m_checked_at = options.m_now;
			result.m_checked   = true;
		}

		version_t  latest;
		const bool newer    = parse_version( cache.m_latest.c_str( ), latest ) && compare_versions( latest, current ) > 0;
		result.m_state      = newer ? update_state_t::newer : cache.m_reached ? update_state_t::current
		                                                                      : update_state_t::unreachable;
		result.m_latest     = cache.m_latest;
		result.m_page       = cache.m_page;
		result.m_problem    = cache.m_reached ? std::string{ } : cache.m_problem;
		result.m_checked_at = cache.m_checked_at;
		result.m_notify     = newer && cache.m_notified != cache.m_latest;
		if( result.m_notify )
			cache.m_notified = cache.m_latest;

		if( !result.m_checked && !result.m_notify )
			return true;

		return write_cache( path, cache );
	}
}

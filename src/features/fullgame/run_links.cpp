#include "run_links.h"

#include <cstring>

namespace p2sr::run_demos {
	namespace {
		bool ends_with( const std::string& text, const char* tail ) {
			const std::size_t size = std::strlen( tail );
			return text.size( ) >= size && text.compare( text.size( ) - size, size, tail ) == 0;
		}

		// the host of an http(s) URL, lower case; empty when it isn't one.
		std::string url_host( const std::string& url ) {
			const std::size_t scheme = url.find( "://" );
			if( scheme == std::string::npos ||
			    ( url.compare( 0, scheme, "https" ) != 0 && url.compare( 0, scheme, "http" ) != 0 ) )
				return { };

			const std::size_t start = scheme + 3;
			const std::size_t end   = url.find_first_of( "/?#:", start );

			std::string host = url.substr( start, end == std::string::npos ? std::string::npos : end - start );
			for( char& character : host ) {
				if( character >= 'A' && character <= 'Z' )
					character = static_cast< char >( character - 'A' + 'a' );
			}

			return host;
		}

		bool host_is( const std::string& host, const char* domain ) {
			return host == domain || ends_with( host, ( std::string{ "." } + domain ).c_str( ) );
		}

		// a query parameter's value, decoded; empty when it isn't there.
		std::string query_value( const std::string& url, const char* name ) {
			const std::size_t query = url.find( '?' );
			if( query == std::string::npos )
				return { };

			const std::string key = std::string{ name } + "=";
			std::size_t       at  = query + 1;
			while( at < url.size( ) ) {
				std::size_t end = url.find_first_of( "&#", at );
				if( end == std::string::npos )
					end = url.size( );

				if( url.compare( at, key.size( ), key ) == 0 )
					return percent_decoded( url.substr( at + key.size( ), end - at - key.size( ) ) );

				if( end >= url.size( ) || url[ end ] == '#' )
					break;

				at = end + 1;
			}

			return { };
		}

		// the path part after a marker, up to the next '/', '?' or '#'.
		std::string path_part_after( const std::string& url, const char* marker ) {
			const std::size_t at = url.find( marker );
			if( at == std::string::npos )
				return { };

			const std::size_t start = at + std::strlen( marker );
			const std::size_t end   = url.find_first_of( "/?#", start );

			return url.substr( start, end == std::string::npos ? std::string::npos : end - start );
		}

		link_t classify( const std::string& url ) {
			link_t            link{ host_t::unknown, url, {} };
			const std::string host = url_host( url );
			if( host_is( host, "drive.google.com" ) || host_is( host, "docs.google.com" ) ) {
				std::string folder = path_part_after( url, "/folders/" );
				if( folder.empty( ) && url.find( "/folderview" ) != std::string::npos )
					folder = query_value( url, "id" );

				if( drive_id( folder ) )
					return { host_t::drive_folder, url, folder };

				std::string file = path_part_after( url, "/file/d/" );
				if( file.empty( ) )
					file = query_value( url, "id" );

				if( drive_id( file ) )
					return { host_t::drive_file, url, file };

				return link;
			}

			if( host_is( host, "dropbox.com" ) )
				link.m_host = host_t::dropbox;
			else if( host_is( host, "mediafire.com" ) )
				link.m_host = host_t::mediafire;
			else if( host_is( host, "youtube.com" ) || host_is( host, "youtu.be" ) || host_is( host, "twitch.tv" ) ||
			         host_is( host, "bilibili.com" ) || host_is( host, "nicovideo.jp" ) )
				link.m_host = host_t::video;

			return link;
		}

		// where a URL written in text ends: white space, or a bracket or
		// quote around it, and no full stop or comma just after it.
		std::size_t url_end( const std::string& text, std::size_t start ) {
			std::size_t end = start;
			while( end < text.size( ) && !std::strchr( " \t\r\n<>\"'()[]{}", text[ end ] ) )
				++end;
			while( end > start && std::strchr( ".,;:!", text[ end - 1 ] ) )
				--end;

			return end;
		}
	}

	bool drive_id( const std::string& text ) noexcept {
		if( text.size( ) < 10 || text.size( ) > 128 )
			return false;

		for( const char character : text ) {
			const bool alnum = ( character >= 'a' && character <= 'z' ) || ( character >= 'A' && character <= 'Z' ) ||
			                   ( character >= '0' && character <= '9' );
			if( !alnum && character != '_' && character != '-' )
				return false;
		}

		return true;
	}

	std::string percent_decoded( const std::string& text ) {
		const auto digit = []( char character ) {
			if( character >= '0' && character <= '9' )
				return character - '0';

			if( character >= 'a' && character <= 'f' )
				return character - 'a' + 10;

			if( character >= 'A' && character <= 'F' )
				return character - 'A' + 10;

			return -1;
		};

		std::string out;

		for( std::size_t at = 0; at < text.size( ); ++at ) {
			if( text[ at ] == '%' && at + 2 < text.size( ) && digit( text[ at + 1 ] ) >= 0 &&
			    digit( text[ at + 2 ] ) >= 0 ) {
				out += static_cast< char >( digit( text[ at + 1 ] ) * 16 + digit( text[ at + 2 ] ) );
				at += 2;
				continue;
			}

			out += text[ at ];
		}

		return out;
	}

	std::vector< link_t > find_links( const std::string& text ) {
		std::vector< link_t > links;
		std::size_t           at = 0;
		while( ( at = text.find( "http", at ) ) != std::string::npos ) {
			const std::size_t end = url_end( text, at );
			std::string       url = text.substr( at, end - at );
			at                    = end > at ? end : at + 4;

			if( url_host( url ).empty( ) )
				continue;

			// a Steam link filter only wraps the link it names.
			if( host_is( url_host( url ), "steamcommunity.com" ) && url.find( "/linkfilter/" ) != std::string::npos ) {
				const std::string inner = query_value( url, "u" ).empty( ) ? query_value( url, "url" )
				                                                           : query_value( url, "u" );
				if( !url_host( inner ).empty( ) )
					url = inner;
			}

			link_t link = classify( url );
			bool   seen = false;

			for( const link_t& known : links ) {
				// one Drive file or folder linked twice, or the same URL.
				if( known.m_url == link.m_url ||
				    ( !link.m_id.empty( ) && known.m_host == link.m_host && known.m_id == link.m_id ) )
					seen = true;
			}

			if( !seen )
				links.push_back( std::move( link ) );
		}

		return links;
	}

	std::string drive_file_url( const std::string& id ) {
		return "https://drive.usercontent.google.com/download?id=" + id + "&export=download";
	}

	std::string drive_folder_url( const std::string& id ) {
		return "https://drive.google.com/embeddedfolderview?id=" + id;
	}

	std::string dropbox_url( const std::string& url ) {
		std::string out = url.substr( 0, url.find( '#' ) );

		for( const char* off : { "?dl=0", "&dl=0" } ) {
			const std::size_t at = out.find( off );
			if( at != std::string::npos ) {
				out[ at + 4 ] = '1';
				return out;
			}
		}

		if( out.find( "?dl=1" ) != std::string::npos || out.find( "&dl=1" ) != std::string::npos )
			return out;

		return out + ( out.find( '?' ) == std::string::npos ? "?dl=1" : "&dl=1" );
	}

	std::string url_file_name( const std::string& url ) {
		const std::size_t scheme = url.find( "://" );
		const std::size_t end    = url.find_first_of( "?#", scheme == std::string::npos ? 0 : scheme + 3 );
		const std::string path   = url.substr( 0, end );

		const std::size_t slash = path.rfind( '/' );
		if( slash == std::string::npos || slash < ( scheme == std::string::npos ? 0 : scheme + 3 ) )
			return { };

		return percent_decoded( path.substr( slash + 1 ) );
	}
}

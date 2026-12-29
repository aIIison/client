#include "run_links.h"

#include "text.h"

#include <cstring>
#include <utility>

namespace p2sr::run_demos {
	namespace {
		// the piece of text from start to the next of the characters in ends, or to its end.
		std::string piece( const std::string& text, std::size_t start, const char* ends ) {
			const std::size_t end = text.find_first_of( ends, start );
			if( end == std::string::npos )
				return text.substr( start );

			return text.substr( start, end - start );
		}

		// the host of an http(s) URL, lower case; empty when it isn't one.
		std::string url_host( const std::string& url ) {
			const std::size_t separator = url.find( "://" );
			if( separator == std::string::npos )
				return { };

			const std::string scheme = url.substr( 0, separator );
			if( scheme != "https" && scheme != "http" )
				return { };

			const std::size_t host = separator + std::strlen( "://" );

			return lowercase( piece( url, host, "/?#:" ) );
		}

		// the domain itself, or a name under it.
		bool host_is( const std::string& host, const char* domain ) {
			return host == domain || ends_with( host, ( std::string{ "." } + domain ).c_str( ) );
		}

		// a query parameter's value, decoded; empty when it isn't there.
		std::string query_value( const std::string& url, const char* name ) {
			const std::string key = std::string{ name } + "=";

			// one parameter after another, up to the fragment.
			std::size_t at = url.find( '?' );
			while( at != std::string::npos && url[ at ] != '#' ) {
				const std::size_t start = at + 1;
				if( url.compare( start, key.size( ), key ) == 0 )
					return percent_decoded( piece( url, start + key.size( ), "&#" ) );

				at = url.find_first_of( "&#", start );
			}

			return { };
		}

		// the path part after a marker, up to the next '/', '?' or '#'.
		std::string path_part_after( const std::string& url, const char* marker ) {
			const std::size_t at = url.find( marker );
			if( at == std::string::npos )
				return { };

			return piece( url, at + std::strlen( marker ), "/?#" );
		}

		// a Google Drive link: a folder or a file, by its id.
		link_t drive_link( const std::string& url ) {
			// a folder's id is in the path, or in an older link's query.
			std::string folder = path_part_after( url, "/folders/" );
			if( folder.empty( ) && url.find( "/folderview" ) != std::string::npos )
				folder = query_value( url, "id" );

			if( drive_id( folder ) )
				return { host_t::drive_folder, url, folder };

			// so is a file's.
			std::string file = path_part_after( url, "/file/d/" );
			if( file.empty( ) )
				file = query_value( url, "id" );

			if( drive_id( file ) )
				return { host_t::drive_file, url, file };

			return { host_t::unknown, url, {} };
		}

		bool video_host( const std::string& host ) {
			for( const char* domain : { "youtube.com", "youtu.be", "twitch.tv", "bilibili.com", "nicovideo.jp" } ) {
				if( host_is( host, domain ) )
					return true;
			}

			return false;
		}

		link_t classify( const std::string& url ) {
			const std::string host = url_host( url );

			if( host_is( host, "drive.google.com" ) || host_is( host, "docs.google.com" ) )
				return drive_link( url );

			if( host_is( host, "dropbox.com" ) )
				return { host_t::dropbox, url, {} };

			if( host_is( host, "mediafire.com" ) )
				return { host_t::mediafire, url, {} };

			return { video_host( host ) ? host_t::video : host_t::unknown, url, {} };
		}

		// the link a Steam link filter wraps, or the URL itself.
		std::string unwrapped( const std::string& url ) {
			if( !host_is( url_host( url ), "steamcommunity.com" ) || url.find( "/linkfilter/" ) == std::string::npos )
				return url;

			std::string inner = query_value( url, "u" );
			if( inner.empty( ) )
				inner = query_value( url, "url" );

			return url_host( inner ).empty( ) ? url : inner;
		}

		// one Drive file or folder linked twice, or the same URL.
		bool same_link( const link_t& left, const link_t& right ) {
			if( left.m_url == right.m_url )
				return true;

			return !left.m_id.empty( ) && left.m_host == right.m_host && left.m_id == right.m_id;
		}

		// where a URL written in text ends: white space, or a bracket or quote around it, and no full stop or
		// comma just after it.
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
			if( !letter_or_digit( character ) && character != '_' && character != '-' )
				return false;
		}

		return true;
	}

	std::string percent_decoded( const std::string& text ) {
		std::string decoded;

		for( std::size_t at = 0; at < text.size( ); ++at ) {
			// a '%' without two hex digits after it stays as it is.
			const bool escape = text[ at ] == '%' && at + 2 < text.size( );
			const int  high   = escape ? hex_value( text[ at + 1 ] ) : -1;
			const int  low    = escape ? hex_value( text[ at + 2 ] ) : -1;

			if( high < 0 || low < 0 ) {
				decoded += text[ at ];
				continue;
			}

			// the byte the two digits stand for.
			decoded += static_cast< char >( high * 16 + low );
			at += 2;
		}

		return decoded;
	}

	std::vector< link_t > find_links( const std::string& text ) {
		std::vector< link_t > links;
		std::size_t           at = 0;

		while( ( at = text.find( "http", at ) ) != std::string::npos ) {
			// the URL written here; the search goes on after it.
			const std::size_t end = url_end( text, at );
			const std::string url = text.substr( at, end - at );
			at                    = end;

			if( url_host( url ).empty( ) )
				continue;

			// each link once.
			const link_t link = classify( unwrapped( url ) );
			bool         seen = false;

			for( const link_t& known : links )
				seen = seen || same_link( known, link );

			if( !seen )
				links.push_back( link );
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
		std::string direct = url.substr( 0, url.find( '#' ) );

		// dl=0 shows a page: ask for the file.
		for( const char* page : { "?dl=0", "&dl=0" } ) {
			const std::size_t at = direct.find( page );
			if( at != std::string::npos ) {
				direct[ at + 4 ] = '1';
				return direct;
			}
		}

		// it asks for the file already.
		if( direct.find( "?dl=1" ) != std::string::npos || direct.find( "&dl=1" ) != std::string::npos )
			return direct;

		const bool has_query = direct.find( '?' ) != std::string::npos;

		return direct + ( has_query ? "&dl=1" : "?dl=1" );
	}

	std::string url_file_name( const std::string& url ) {
		// where the host begins.
		const std::size_t scheme = url.find( "://" );
		const std::size_t start  = scheme == std::string::npos ? 0 : scheme + std::strlen( "://" );

		// the last part of the path; a URL that ends with its host has none.
		const std::string path  = url.substr( 0, url.find_first_of( "?#", start ) );
		const std::size_t slash = path.rfind( '/' );
		if( slash == std::string::npos || slash < start )
			return { };

		return percent_decoded( path.substr( slash + 1 ) );
	}
}

#include "board_key.h"

#include "files.h"
#include "folders.h"
#include "json.h"
#include "text.h"

#include <algorithm>
#include <cstring>
#include <string_view>
#include <system_error>

// the boards' submit key: its form, the files it comes in, and the client's own.
namespace p2sr::board_submit {
	namespace {
		namespace fs = std::filesystem;

		constexpr std::string_view key_file_ending{ ".key" };

		bool digit( char character ) noexcept {
			return character >= '0' && character <= '9';
		}

		bool key_character( char character ) noexcept {
			const char lower = lowercase( character );
			return ( lower >= 'a' && lower <= 'z' ) || digit( character );
		}

		// the length of an address's "https://" or "http://"; 0 for another.
		std::size_t scheme_length( const std::string& url ) noexcept {
			for( const std::string_view scheme : { "https://", "http://" } ) {
				if( url.compare( 0, scheme.size( ), scheme ) == 0 )
					return scheme.size( );
			}

			return 0;
		}

		// "autosubmit_beta.key", "autosubmit_beta (1).key" and "autosubmit_beta(1).key" for the first of them.
		bool download_of( const std::string& file, const std::string& name ) {
			if( file == name )
				return true;

			// it starts and ends as the name does.
			const std::size_t stem   = name.size( ) - key_file_ending.size( );
			const bool        starts = file.size( ) > name.size( ) && file.compare( 0, stem, name, 0, stem ) == 0;
			if( !starts || file.compare( file.size( ) - key_file_ending.size( ), std::string::npos, key_file_ending ) != 0 )
				return false;

			// and has only a number in brackets between.
			const std::string_view added =
			    trimmed( std::string_view{ file }.substr( stem, file.size( ) - name.size( ) ) );

			if( added.size( ) < 3 || added.front( ) != '(' || added.back( ) != ')' )
				return false;

			return std::all_of( added.begin( ) + 1, added.end( ) - 1, &digit );
		}
	}

	// -- a key --

	bool valid_key( const std::string& key ) noexcept {
		if( key.size( ) < min_key_length || key.size( ) > max_key_length )
			return false;

		return std::all_of( key.begin( ), key.end( ), &key_character );
	}

	std::string key_from_text( const std::string& text, const std::string& host ) {
		std::string before;
		std::size_t lines{ };

		for( std::size_t position = 0; position < text.size( ); ) {
			const std::string line = trim( next_line( text, position ) );
			if( line.empty( ) )
				continue;

			// the line after this board's host is its key.
			if( ++lines > 1 && !host.empty( ) && before == host && valid_key( line ) )
				return line;

			before = line;
		}

		// or the text is the key alone.
		return lines == 1 && valid_key( before ) ? before : std::string{ };
	}

	std::string key_hint( const std::string& key ) {
		return key.size( ) < 4 ? std::string{ } : "\xE2\x80\xA6" + key.substr( key.size( ) - 4 );
	}

	// -- the boards' addresses --

	std::string host_of( const std::string& url ) {
		const std::size_t start = scheme_length( url );
		if( start == 0 )
			return { };

		const std::string host = url.substr( start, url.find_first_of( "/?#", start ) - start );

		// an address with a user name isn't the boards'.
		return host.find( '@' ) == std::string::npos ? lowercase( host ) : std::string{ };
	}

	std::string key_page_url( const std::string& base ) {
		const std::string host = host_of( base );
		if( host.empty( ) )
			return { };

		return base.substr( 0, scheme_length( base ) ) + host + "/more/settings?tab=account";
	}

	bool real_board( const std::string& url ) {
		constexpr std::string_view domain{ ".portal2.sr" };

		// "portal2.sr" itself ends so too with the dot before it.
		const std::string host = "." + host_of( url );
		const bool        ours = host.size( ) >= domain.size( ) &&
		                  host.compare( host.size( ) - domain.size( ), domain.size( ), domain ) == 0;

		return ours && url.compare( 0, 8, "https://" ) == 0;
	}

	bool fake_board( const std::string& url ) noexcept {
		for( const std::string_view start : { "http://127.0.0.1:", "http://localhost:" } ) {
			if( url.compare( 0, start.size( ), start ) != 0 )
				continue;

			// only a port follows, with nothing that could make this another host's address.
			const std::size_t port = url.size( ) - start.size( );
			return port > 0 && port <= 5 && std::all_of( url.end( ) - static_cast< std::ptrdiff_t >( port ), url.end( ), &digit );
		}

		return false;
	}

	// -- the key files --

	const char* key_file_name( const std::string& host ) noexcept {
		return host == "board.portal2.sr" ? "autosubmit.key" : "autosubmit_beta.key";
	}

	std::string read_key_file( const std::string& path, const std::string& host ) {
		std::string text;
		return read_file( path, text, max_key_file ) ? key_from_text( text, host ) : std::string{ };
	}

	std::string newest_key_file( const std::string& folder, const std::string& name, fs::file_time_type since ) {
		std::string        newest;
		fs::file_time_type newest_time = since;

		std::error_code        error;
		fs::directory_iterator file{ fs::u8path( folder ), error };

		for( ; !error && file != fs::directory_iterator{ }; file.increment( error ) ) {
			const std::string path = path_text( file->path( ) );
			if( !download_of( base_name( path ), name ) )
				continue;

			// when was it written?
			std::error_code          unreadable;
			const fs::file_time_type written = file->last_write_time( unreadable );

			if( unreadable || written <= newest_time )
				continue;

			newest      = path;
			newest_time = written;
		}

		return newest;
	}

	// -- the client's own file --

	std::string write_account( const account_t& account ) {
		json::Writer file;
		file.begin_object( );
		file.member( "host", account.m_host );
		file.member( "key", account.m_key );
		file.member( "profile", account.m_profile );
		file.end_object( );

		return file.str( ) + "\n";
	}

	account_t read_account( const std::string& text ) {
		json::value_t root;
		if( !json::parse( text.data( ), text.size( ), root ) )
			return { };

		account_t account{ };
		account.m_host    = json::text( root, "host" );
		account.m_key     = json::text( root, "key" );
		account.m_profile = json::text( root, "profile" );

		return account.m_host.empty( ) || !valid_key( account.m_key ) ? account_t{ } : account;
	}
}

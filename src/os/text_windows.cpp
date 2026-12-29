#include "text_windows.h"

#include <Windows.h>

#include <cstdio>
#include <iterator>

namespace p2sr::os {
	namespace {
		std::string from_wide( const wchar_t* text, std::size_t length, UINT code_page ) {
			if( !text || length == 0 )
				return { };

			const int size = WideCharToMultiByte( code_page, 0, text, static_cast< int >( length ), nullptr, 0, nullptr,
			                                      nullptr );
			if( size <= 0 )
				return { };

			std::string out( static_cast< std::size_t >( size ), '\0' );
			WideCharToMultiByte( code_page, 0, text, static_cast< int >( length ), out.data( ), size, nullptr,
			                     nullptr );

			return out;
		}
	}

	std::wstring to_wide( const std::string& text ) {
		if( text.empty( ) )
			return { };

		const int length = MultiByteToWideChar( CP_UTF8, MB_ERR_INVALID_CHARS, text.data( ),
		                                        static_cast< int >( text.size( ) ), nullptr, 0 );
		if( length <= 0 )
			return { };

		std::wstring out( static_cast< std::size_t >( length ), L'\0' );
		MultiByteToWideChar( CP_UTF8, MB_ERR_INVALID_CHARS, text.data( ), static_cast< int >( text.size( ) ),
		                     out.data( ), length );

		return out;
	}

	std::string to_utf8( const wchar_t* text, std::size_t length ) {
		return from_wide( text, length, CP_UTF8 );
	}

	std::string to_utf8( const std::wstring& text ) {
		return from_wide( text.data( ), text.size( ), CP_UTF8 );
	}

	std::string to_ansi( const std::wstring& text ) {
		// the A functions follow SetFileApisToOEM, so match whichever is set.
		return from_wide( text.data( ), text.size( ), AreFileApisANSI( ) ? CP_ACP : CP_OEMCP );
	}

	std::wstring from_ansi( const std::string& text ) {
		const UINT code_page = AreFileApisANSI( ) ? CP_ACP : CP_OEMCP;
		const int  size      = static_cast< int >( text.size( ) );
		const int  length    = MultiByteToWideChar( code_page, 0, text.data( ), size, nullptr, 0 );

		if( length <= 0 )
			return { };

		std::wstring out( static_cast< std::size_t >( length ), L'\0' );
		MultiByteToWideChar( code_page, 0, text.data( ), size, out.data( ), length );

		return out;
	}

	std::wstring to_wide_path( const std::string& path ) {
		std::wstring out = to_wide( path );
		for( wchar_t& character : out ) {
			if( character == L'/' )
				character = L'\\';
		}

		return out;
	}

	std::string to_utf8_path( const wchar_t* path, std::size_t length ) {
		std::string out = to_utf8( path, length );
		for( char& character : out ) {
			if( character == '\\' )
				character = '/';
		}

		return out;
	}

	std::string system_error_text( unsigned long code ) {
		wchar_t     buffer[ 512 ]{ };
		const DWORD length = FormatMessageW( FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, nullptr, code,
		                                     0, buffer, static_cast< DWORD >( std::size( buffer ) ), nullptr );

		// without the full stop and the line break it ends with.
		std::wstring text( buffer, length );
		text.erase( text.find_last_not_of( L"\r\n ." ) + 1 );

		char number[ 32 ]{ };
		std::snprintf( number, sizeof( number ), "error %lu", code );

		if( text.empty( ) )
			return number;

		return to_utf8( text ) + " (" + number + ")";
	}
}

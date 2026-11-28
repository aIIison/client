#include "boot_text.h"

#include <Windows.h>

#include <cstdio>
#include <iterator>

namespace p2sr::boot {
	namespace {
		std::string from_wide( const std::wstring& text, UINT code_page ) {
			if( text.empty( ) )
				return { };

			const int length = WideCharToMultiByte( code_page, 0, text.data( ), static_cast< int >( text.size( ) ), nullptr, 0, nullptr, nullptr );
			if( length <= 0 )
				return { };

			std::string result( static_cast< std::size_t >( length ), '\0' );
			WideCharToMultiByte( code_page, 0, text.data( ), static_cast< int >( text.size( ) ), result.data( ), length, nullptr, nullptr );

			return result;
		}
	}

	std::wstring to_wide( const std::string& text ) {
		if( text.empty( ) )
			return { };

		const int length = MultiByteToWideChar( CP_UTF8, MB_ERR_INVALID_CHARS, text.data( ), static_cast< int >( text.size( ) ), nullptr, 0 );
		if( length <= 0 )
			return { };

		std::wstring result( static_cast< std::size_t >( length ), L'\0' );
		MultiByteToWideChar( CP_UTF8, MB_ERR_INVALID_CHARS, text.data( ), static_cast< int >( text.size( ) ), result.data( ), length );

		return result;
	}

	std::string to_utf8( const std::wstring& text ) {
		return from_wide( text, CP_UTF8 );
	}

	std::string to_ansi( const std::wstring& text ) {
		// the ...A functions follow SetFileApisToOEM, so match whichever is set.
		return from_wide( text, AreFileApisANSI( ) ? CP_ACP : CP_OEMCP );
	}

	std::string system_error_text( unsigned long code ) {
		wchar_t      buffer[ 512 ]{ };
		const DWORD  length = FormatMessageW( FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, nullptr, code, 0, buffer, static_cast< DWORD >( std::size( buffer ) ), nullptr );
		std::wstring text( buffer, length );
		while( !text.empty( ) && ( text.back( ) == L'\n' || text.back( ) == L'\r' || text.back( ) == L' ' || text.back( ) == L'.' ) )
			text.pop_back( );

		char number[ 32 ]{ };
		std::snprintf( number, sizeof( number ), "error %lu", code );
		if( text.empty( ) )
			return number;

		return to_utf8( text ) + " (" + number + ")";
	}
}

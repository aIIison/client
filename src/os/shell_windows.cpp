#include "shell.h"

#include "text_windows.h"

#include <Windows.h>
#include <objbase.h>
#include <shellapi.h>
#include <shlobj.h>

#include <cstring>
#include <cwchar>
#include <filesystem>
#include <string>
#include <system_error>
#include <thread>
#include <utility>

#pragma comment( lib, "shell32.lib" )
#pragma comment( lib, "ole32.lib" )

namespace p2sr::os {
	namespace {
		// COM is set up first, as ShellExecute asks.
		void execute( const std::wstring& target, const wchar_t* verb ) {
			const HRESULT com = CoInitializeEx( nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE );
			ShellExecuteW( nullptr, verb, target.c_str( ), nullptr, nullptr, SW_SHOWNORMAL );

			if( SUCCEEDED( com ) )
				CoUninitialize( );
		}

		// it can take a while (it may start the browser or wake a shell extension), so
		// it runs on a thread of its own that ends with the call.
		bool shell_open( std::wstring target, const wchar_t* verb ) {
			try {
				std::thread{ &execute, std::move( target ), verb }.detach( );
			} catch( ... ) {
				return false;
			}

			return true;
		}

		// what is there has to be of that type.
		bool open_path( const char* path, std::filesystem::file_type type, const wchar_t* verb ) {
			if( !path || !path[ 0 ] )
				return false;

			std::error_code error;

			if( std::filesystem::status( std::filesystem::u8path( path ), error ).type( ) != type )
				return false;

			std::wstring wide = to_wide_path( path );

			return !wide.empty( ) && shell_open( std::move( wide ), verb );
		}
	}

	bool open_url( const char* url ) {
		if( !web_url( url ) )
			return false;

		std::wstring wide = to_wide( url );

		return !wide.empty( ) && shell_open( std::move( wide ), L"open" );
	}

	bool open_folder( const char* path ) {
		return open_path( path, std::filesystem::file_type::directory, L"explore" );
	}

	bool open_text_file( const char* path ) {
		return open_path( path, std::filesystem::file_type::regular, L"open" );
	}

	bool copy_text( const char* text ) {
		if( !text )
			return false;

		const std::wstring wide  = to_wide( text );
		const SIZE_T       bytes = ( wide.size( ) + 1 ) * sizeof( wchar_t );

		// the clipboard takes a movable block of UTF-16.
		HGLOBAL block = GlobalAlloc( GMEM_MOVEABLE, bytes );
		if( !block )
			return false;

		void* data = GlobalLock( block );
		if( !data ) {
			GlobalFree( block );
			return false;
		}

		std::memcpy( data, wide.c_str( ), bytes );
		GlobalUnlock( block );

		if( !OpenClipboard( nullptr ) ) {
			GlobalFree( block );
			return false;
		}

		// once SetClipboardData takes the block, the clipboard owns it.
		const bool set = EmptyClipboard( ) && SetClipboardData( CF_UNICODETEXT, block );
		CloseClipboard( );

		if( !set )
			GlobalFree( block );

		return set;
	}

	bool paste_text( std::string& out ) {
		out.clear( );

		if( !IsClipboardFormatAvailable( CF_UNICODETEXT ) || !OpenClipboard( nullptr ) )
			return false;

		// the clipboard keeps the block; it is only read while the clipboard is open.
		if( HANDLE block = GetClipboardData( CF_UNICODETEXT ) ) {
			if( const auto* text = static_cast< const wchar_t* >( GlobalLock( block ) ) ) {
				const std::size_t capacity = GlobalSize( block ) / sizeof( wchar_t );
				out                        = to_utf8( text, wcsnlen( text, capacity ) );
				GlobalUnlock( block );
			}
		}

		CloseClipboard( );

		return !out.empty( );
	}

	std::string downloads_folder( ) {
		PWSTR       path{ };
		std::string folder;

		if( SUCCEEDED( SHGetKnownFolderPath( FOLDERID_Downloads, 0, nullptr, &path ) ) )
			folder = to_utf8_path( path, std::wcslen( path ) );

		CoTaskMemFree( path );
		return folder;
	}
}

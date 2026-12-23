#include "file_sync.h"

#include "text_windows.h"

#include <Windows.h>

namespace p2sr::os {
	bool sync_file( const std::string& path ) {
		const std::wstring wide = to_wide_path( path );
		if( wide.empty( ) )
			return false;

		const DWORD attributes = GetFileAttributesW( wide.c_str( ) );
		if( attributes == INVALID_FILE_ATTRIBUTES )
			return false;

		if( attributes & FILE_ATTRIBUTE_DIRECTORY )
			return true;

		const HANDLE file = CreateFileW( wide.c_str( ), GENERIC_WRITE,
		                                 FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
		                                 FILE_ATTRIBUTE_NORMAL, nullptr );
		if( file == INVALID_HANDLE_VALUE )
			return false;

		const bool flushed = FlushFileBuffers( file ) != 0;
		CloseHandle( file );

		return flushed;
	}
}

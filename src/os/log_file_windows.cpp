#include "log_file.h"

#include "text_windows.h"

#include <Windows.h>

namespace p2sr::os {
	bool LogFile::open( const std::string& path ) {
		if( m_file != closed )
			return true;

		const HANDLE file = CreateFileW( to_wide_path( path ).c_str( ), FILE_APPEND_DATA,
		                                 FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_ALWAYS,
		                                 FILE_ATTRIBUTE_NORMAL, nullptr );

		// an invalid handle is -1 too.
		m_file = reinterpret_cast< std::intptr_t >( file );
		return m_file != closed;
	}

	void LogFile::write( const char* line, std::size_t length ) const noexcept {
		DWORD written{ };

		if( m_file != closed )
			WriteFile( reinterpret_cast< HANDLE >( m_file ), line, static_cast< DWORD >( length ), &written, nullptr );
	}
}

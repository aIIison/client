#include "log_file.h"

#include <fcntl.h>
#include <unistd.h>

namespace p2sr::os {
	bool LogFile::open( const std::string& path ) {
		if( m_file != closed )
			return true;

		// close-on-exec, so a game the boot step starts doesn't inherit it.
		m_file = ::open( path.c_str( ), O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0644 );
		return m_file != closed;
	}

	void LogFile::write( const char* line, std::size_t length ) const noexcept {
		// a log that can't be written has nowhere to say so.
		if( m_file != closed && ::write( static_cast< int >( m_file ), line, length ) < 0 )
			return;
	}
}

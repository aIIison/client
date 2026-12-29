#include "file_sync.h"

#include <fcntl.h>
#include <unistd.h>

namespace p2sr::os {
	bool sync_file( const std::string& path ) {
		const int file = open( path.c_str( ), O_RDONLY | O_CLOEXEC );
		if( file < 0 )
			return false;

		const bool flushed = fsync( file ) == 0;
		close( file );

		return flushed;
	}

	std::FILE* open_shared( const std::string& path ) {
		return std::fopen( path.c_str( ), "rbe" );
	}
}

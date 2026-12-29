#include "file_hooks.h"

#include "patches.h"

#include <cstdio>
#include <cstring>

namespace p2sr::savestates::guards::files {

	namespace {

		FILE* track( FILE* file, const char* mode ) {
			if( file )
				opened( reinterpret_cast< std::uintptr_t >( file ),
				        std::strpbrk( mode, "wa+" ) ? object_t::written_file : object_t::file );

			return file;
		}

		FILE* open( const char* path, const char* mode ) {
			return track( std::fopen( path, mode ), mode );
		}

		FILE* open64( const char* path, const char* mode ) {
			return track( fopen64( path, mode ), mode );
		}

		int close( FILE* file ) {
			if( closing( reinterpret_cast< std::uintptr_t >( file ) ) )
				return std::fclose( file );

			// it stays open, but whoever reads it next finds it written.
			return std::fflush( file );
		}

	}

	bool install_hooks( ) {
		return replace_import( "fopen", reinterpret_cast< void* >( &open ) ) &&
		       replace_import( "fopen64", reinterpret_cast< void* >( &open64 ) ) &&
		       replace_import( "fclose", reinterpret_cast< void* >( &close ) );
	}

	void close_file( std::uintptr_t handle ) {
		std::fclose( reinterpret_cast< FILE* >( handle ) );
	}

}

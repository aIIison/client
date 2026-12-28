#include "runtime_library_linux.h"

#include "boot_launch.h"
#include "files.h"

#include <dlfcn.h>

namespace p2sr::splash {
	namespace {
		constexpr const char* scout{ "/steamapps/common/SteamLinuxRuntime" };

		void* from_runtime( const std::string& folder, const char* name ) {
			const std::string path = folder + "/steam-runtime/usr/lib/i386-linux-gnu/" + name;
			return dlopen( path.c_str( ), RTLD_NOW );
		}
	}

	void* runtime_library( const std::string& steam, const char* name ) {
		void* const system = dlopen( name, RTLD_NOW );
		if( system || steam.empty( ) )
			return system;

		if( void* library = from_runtime( steam + steam_libraries, name ) )
			return library;

		if( void* library = from_runtime( steam + scout, name ) )
			return library;

		// SteamLinuxRuntime can be installed on a different drive.
		std::string folders;
		if( !read_file( steam + "/steamapps/libraryfolders.vdf", folders ) )
			return nullptr;

		for( const std::string& folder : boot::steam_library_folders( folders ) ) {
			if( folder.empty( ) || folder.front( ) != '/' || folder == steam )
				continue;

			if( void* library = from_runtime( folder + scout, name ) )
				return library;
		}

		return nullptr;
	}
}

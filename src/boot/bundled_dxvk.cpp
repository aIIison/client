#include "bundled_dxvk.h"

#include "os.h"
#include "user_data.h"

#include <cstdint>
#include <filesystem>
#include <system_error>

namespace p2sr::boot {
	bool load_bundled_dxvk( const std::string& client_folder, std::string& problem ) {
		const std::string path = client_folder + "/" + bundled_dxvk_file;

		// a DXVK already loaded is the one the game gets: ours from an earlier
		// call, or another one when the core was loaded after the engine.
		if( const std::uintptr_t loaded = os::find_module( dxvk_module_name ) ) {
			if( os::find_module( path.c_str( ) ) == loaded )
				return true;

			problem = std::string{ "another " } + dxvk_module_name + " was loaded first, from " +
			          os::module_path( loaded );

			return false;
		}

		std::error_code error;

		if( !std::filesystem::is_regular_file( std::filesystem::u8path( path ), error ) ) {
			problem = std::string{ bundled_dxvk_file } + " is missing from the client folder; reinstall the client";
			return false;
		}

		// what the copy needs to find in the environment, before it starts.
		if( os::dxvk_environment_name )
			os::set_environment_default( os::dxvk_environment_name, os::dxvk_environment_value );

		// never freed: the game renders through it until the process ends.
		if( !os::load_library( path.c_str( ) ) ) {
			problem = path + " couldn't be loaded";
			return false;
		}

		return true;
	}
}

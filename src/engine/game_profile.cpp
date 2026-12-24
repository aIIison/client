#include "game_profile.h"

#include "linux_build.h"
#include "portal2_context.h"
#include "text.h"

#include <string>

namespace p2sr::game {
	namespace {

		// the client module's path in the game's folder, with '/' on both OSes.
		constexpr const char* portal2_client{ os::linux_build ? "portal2/bin/linux32/client.so"
		                                                      : "portal2/bin/client.dll" };

		bool g_active{ };

		// a path in lowercase with every run of '/' made one: Linux Portal 2 loads its client module as
		// ".../portal2/bin//linux32/client.so". paths are UTF-8, and only ASCII letters are lowered, which covers the
		// game's own folder and file names.
		std::string normalised( const std::string& path ) {
			std::string out;
			out.reserve( path.size( ) );

			for( char character : path ) {
				character = lowercase( character );
				if( character == '/' && !out.empty( ) && out.back( ) == '/' )
					continue;

				out += character;
			}

			return out;
		}

		bool path_ends_with( const std::string& path, const char* suffix ) {
			return ends_with( path, normalised( suffix ).c_str( ) );
		}

	}

	bool detect( const portal2_modules_t& modules ) noexcept {
		// the client module sits in the game's own bin folder, so its path says which game runs.
		g_active = modules.m_client && path_ends_with( normalised( modules.m_client.path( ) ), portal2_client );
		return g_active;
	}

	bool active( ) noexcept {
		return g_active;
	}

}

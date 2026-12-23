#include "game_profile.h"

#include "engine_signatures.h"
#include "fixes_signatures.h"
#include "frontend_signatures.h"
#include "platform_signatures.h"
#include "portal2_context.h"
#include "text.h"

#include <string>

namespace p2sr::game {
	namespace {

		const profile_t* g_active{ };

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
			return suffix && suffix[ 0 ] && ends_with( path, normalised( suffix ).c_str( ) );
		}

	}

	const profile_t& portal2( ) noexcept {
		static const profile_t instance{ "Portal 2", &portal2_engine_signatures( ), &portal2_platform_signatures( ),
		                                 &portal2_fixes_signatures( ), &portal2_frontend_signatures( ) };

		return instance;
	}

	const profile_t* detect( const portal2_modules_t& modules ) noexcept {
		g_active = nullptr;

		if( !modules.m_client )
			return nullptr;

		// the client module sits in each game's own bin folder, so its path says which game runs. another game would add
		// its own profile_t and one check below.
		const std::string client_path = normalised( modules.m_client.path( ) );
		if( path_ends_with( client_path, portal2( ).engine->client_path ) )
			g_active = &portal2( );

		return g_active;
	}

	const profile_t* active( ) noexcept {
		return g_active;
	}

}

#include "game_profile.h"

#include "engine_signatures.h"
#include "fixes_signatures.h"
#include "frontend_signatures.h"
#include "platform_signatures.h"
#include "portal2_context.h"

#include <string>

namespace p2sr::game {
	namespace {

		const profile_t* g_active{ };

		// paths are UTF-8; only ASCII letters fold, which covers the game's own
		// directory and file names.
		// also collapses repeated '/': Linux Portal 2 loads its client module as
		// ".../portal2/bin//linux32/client.so".
		std::string lower( std::string value ) {
			std::string out;
			out.reserve( value.size( ) );
			for( char character : value ) {
				if( character >= 'A' && character <= 'Z' )
					character = static_cast< char >( character - 'A' + 'a' );
				if( character == '/' && !out.empty( ) && out.back( ) == '/' )
					continue;
				out += character;
			}
			return out;
		}

		bool path_ends_with( const std::string& path, const char* suffix ) {
			if( !suffix || !suffix[ 0 ] )
				return false;

			const std::string expected = lower( suffix );
			if( path.size( ) < expected.size( ) )
				return false;
			return path.compare( path.size( ) - expected.size( ), expected.size( ), expected ) == 0;
		}

	}

	const profile_t& portal2( ) noexcept {
		static const profile_t instance{ "Portal 2", &portal2_engine_signatures( ), &portal2_platform_signatures( ), &portal2_fixes_signatures( ), &portal2_frontend_signatures( ) };
		return instance;
	}

	const profile_t* detect( const portal2_modules_t& modules ) noexcept {
		g_active = nullptr;
		if( !modules.m_client )
			return nullptr;

		// the client binary sits in each game's own mod bin directory, so its
		// loader path identifies the game just like SAR's mod-directory check.
		// only Portal 2 is supported; another game would add its own profile_t
		// and one detection line below.
		const std::string client_path = lower( modules.m_client.path( ) );
		if( path_ends_with( client_path, portal2( ).engine->client_path ) )
			g_active = &portal2( );
		return g_active;
	}

	const profile_t* active( ) noexcept {
		return g_active;
	}

}

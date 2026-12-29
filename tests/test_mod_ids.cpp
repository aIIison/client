#include "client_ids.h"

#include "test_support.h"
#include "tests.h"

#include <cstddef>
#include <cstdio>
#include <filesystem>
#include <string>
#include <system_error>
#include <vector>

// the names no mod can take, because the client's own screens and data models have them.
namespace p2sr::tests {
	namespace {
		// every name the client binds is reserved, whole ids and a mod's "<id>_<name>" screens alike.
		bool test_client_ids( ) {
			// every listed id is reserved.
			const std::vector< std::string >& ids = mods::client_ids( );
			if( !( ids.size( ) >= 30 ) )
				return false;

			for( const std::string& id : ids )
				if( !mods::client_id( id ) )
					return false;

			// a mod "main" with a screen "menu" would shadow the main menu, and a mod
			// "game_options" with "controls" Keys & mouse.
			if( !( mods::client_id( "main_menu" ) && mods::client_id( "game_options_controls" ) &&
			       mods::client_id( "cm" ) && mods::client_id( "fullgame_menu" ) && mods::client_id( "trigger_editor" ) &&
			       mods::client_id( "hud" ) && mods::client_id( "settings" ) ) )
				return false;

			return !mods::client_id( "theme" ) && !mods::client_id( "theme_about" );
		}

		// every quoted name that is set like this in a text, data-model="cm" or screen_id = "cm": is it reserved?
		bool names_reserved( const std::string& text, const std::string& key, std::size_t& count ) {
			bool all = true;

			for( std::size_t at = text.find( key ); at != std::string::npos; at = text.find( key, at + 1 ) ) {
				const std::size_t quote = text.find_first_not_of( " =", at + key.size( ) );
				if( quote == std::string::npos || text[ quote ] != '"' )
					continue;

				const std::string name = text.substr( quote + 1, text.find( '"', quote + 1 ) - quote - 1 );
				++count;

				if( !mods::client_id( name ) ) {
					std::printf( "  \"%s\" is missing in client_ids.cpp\n", name.c_str( ) );
					all = false;
				}
			}

			return all;
		}

		// the list has every data model a page of the client uses and every screen id in its code.
		bool test_client_ids_complete( ) {
			std::size_t     models{ };
			std::size_t     screens{ };
			bool            all = true;
			std::error_code error;

			for( std::filesystem::recursive_directory_iterator it{ std::filesystem::u8path( fixture_path( "../src" ) ),
			                                                       error },
			     end;
			     !error && it != end; it.increment( error ) ) {
				const std::string kind = it->path( ).extension( ).u8string( );
				const std::string file = it->path( ).u8string( );

				// src/ui/test holds the sandbox's own pages.
				if( kind == ".rml" && it->path( ).parent_path( ).filename( ) != "test" )
					all = names_reserved( read_text( file ), "data-model", models ) && all;
				if( kind == ".h" )
					all = names_reserved( read_text( file ), "screen_id", screens ) && all;
			}

			return all && !error && models > 30 && screens > 20;
		}

		constexpr test_t tests[]{
		    { "mod client ids", test_client_ids },
		    { "mod client ids complete", test_client_ids_complete },
		};
	}

	test_table_t mod_ids_tests( ) noexcept {
		return make_table( tests );
	}
}

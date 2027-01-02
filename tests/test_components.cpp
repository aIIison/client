#include "client.h"
#include "components.h"
#include "run/ghost.h"
#include "run/route_line.h"
#include "test_support.h"
#include "tests.h"

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <regex>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace p2sr::tests {
	namespace {
		// how many classes in the sources of this folder add themselves.
		std::size_t classes_in_sources( const char* folder ) {
			const std::regex adds_itself{
			    "class \\w+( final)? : public (Feature< |(hud::)?HudElement< |Screen< |SelfAdding< \\w+, Component >)" };
			std::size_t found{ };

			for( const auto& file : std::filesystem::recursive_directory_iterator( fixture_path( folder ) ) ) {
				if( file.path( ).extension( ) != ".h" && file.path( ).extension( ) != ".cpp" )
					continue;

				const std::string text = read_text( file.path( ).u8string( ) );
				found += std::distance( std::sregex_iterator{ text.begin( ), text.end( ), adds_itself },
				                        std::sregex_iterator{ } );
			}

			return found;
		}

		// the build kept every one of them, each with a name that no other of its stage has, and there is room for their
		// rows.
		bool test_components_all_there( ) {
			const std::vector< std::string >& names   = component_names( );
			const std::size_t                 written = classes_in_sources( "../src" ) + classes_in_sources( "in_game" );

			Client                                        client;
			std::set< std::pair< std::string, stage_t > > different;

			for( const Component* component : client.components( ).in_order( ) )
				different.emplace( component->name( ), component->stage( ) );

			if( names.size( ) != written )
				std::printf( "  %zu in the build, %zu in the sources\n", names.size( ), written );

			return written > 0 && names.size( ) == written && different.size( ) == names.size( ) &&
			       feature_count( ) <= max_features;
		}

		// however they are mixed, each has a place, and one that needs another goes in after it.
		bool test_components_order( ) {
			Client client;
			bool   passed = true;

			for( std::uint32_t seed = 0; seed < 50 && passed; ++seed ) {
				Components::shuffled = seed;
				const Components components{ client };

				const std::vector< Component* >& order = components.in_order( );
				const auto                       place = [ & ]( const component_entry_t& entry ) {
                    return std::find( order.begin( ), order.end( ), &components.at( entry ) );
				};

				passed = components.misplaced( ).empty( ) && order.size( ) == component_names( ).size( ) &&
				         place( ghost::Ghost::entry( ) ) < place( route_line::RouteLine::entry( ) );
			}

			Components::shuffled = 0;
			return passed;
		}

		// what starts, and what the client says went wrong, in this order. outside the game the fixes say so.
		std::vector< std::string > started( std::uint32_t seed ) {
			const TempFolder folder{ "components" };
			Components::shuffled = seed;

			Client                     client;
			std::vector< std::string > result;
			client.startup( { folder.path( ), false } );
			client.components( ).install( stage_t::first_frame );
			client.components( ).install( stage_t::display );

			for( const Component* component : client.components( ).in_order( ) )
				result.push_back( component->name( ) + std::string{ component->works( ) ? " works" : " is off" } );

			result.insert( result.end( ), client.errors( ).begin( ), client.errors( ).end( ) );
			client.components( ).remove( stage_t::display );
			client.components( ).remove( stage_t::first_frame );
			client.shutdown( );

			Components::shuffled = 0;
			std::sort( result.begin( ), result.end( ) );
			return result;
		}

		// an order that somebody forgot to say shows here: the client starts the same in any other.
		bool test_components_start_mixed( ) {
			const std::vector< std::string > usual = started( 0 );

			return !usual.empty( ) && started( 1 ) == usual && started( 2 ) == usual;
		}

		// one whose needs didn't start stays off and says which.
		bool test_components_need( ) {
			Client client;  // not started, so there is no timer
			client.components( ).install( stage_t::run );

			const auto& errors = client.errors( );
			const auto  says   = [ &errors ]( const char* text ) {
                return std::find( errors.begin( ), errors.end( ), text ) != errors.end( );
			};

			return !client.get< ghost::Ghost >( ).works( ) && !client.get< route_line::RouteLine >( ).works( ) &&
			       says( "pb_ghost: it needs cm_timer, which couldn't start" ) &&
			       says( "route_line: it needs pb_ghost, which couldn't start" ) &&
			       !client.feature_available( route_line::RouteLine::which( ) );
		}

		constexpr test_t tests[]{
		    { "components are all there", test_components_all_there },
		    { "components in any order", test_components_order },
		    { "components start mixed", test_components_start_mixed },
		    { "components that need one that is off", test_components_need },
		};
	}

	const add_tests_t add{ tests };
}

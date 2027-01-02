#include "tests.h"

#include "screen_input.h"
#include "workshop/map_files.h"
#include "workshop_test_support.h"

#include <cstdint>
#include <filesystem>
#include <string>

// deleting workshop maps: the client's own go for good, the game's are never touched.
namespace p2sr::tests {
	namespace {
		using namespace workshop;
		namespace fs = std::filesystem;

		// the page over maps of both folders.
		struct rig_t : workshop_page_rig_t {
			fs::path path( const char* folder, const char* number ) const {
				return fs::u8path( map_folder( folder, number ) );
			}

			// maps 1 to 3 are the client's own, 4 is the game's and 5 in both places.
			bool open( ) {
				const std::string map = make_bsp( "info_player_start" );

				for( const char* number : { "1", "2", "3", "5" } ) {
					add_own( number, ( std::string{ "map" } + number ).c_str( ) );
					add_file( own, number, "thumb77.jpg", "picture" );
				}

				add_file( game, "4", "map4.bsp", map );
				add_file( game, "5", "map5.bsp", map );

				if( !connect( ) || !m_screen.open( ) )
					return false;

				m_screen.show_list( list_t::on_this_pc );

				return lists( 5 );
			}

			// frames until the page lists this many maps.
			bool lists( std::int32_t count ) {
				return frames_until( [ & ] { return m_page.map_count( ) == count; } );
			}

			std::uint64_t marked( ) const {
				const map_t* map = m_page.map( m_page.marked( ) );
				return map ? map->m_id : 0;
			}
		};

		// one of the client's own goes with its picture and folder, after a second press. the mark moves to the next one.
		bool test_delete_own( ) {
			rig_t rig;
			if( !rig.open( ) )
				return false;

			checks_t            check;
			WorkshopScreen&     screen = rig.m_screen;
			const WorkshopPage& page   = rig.m_page;
			screen.mark( 1 );
			check( rig.marked( ) == 2 && page.card( ).m_ours );

			// Escape and another mark both take the question back.
			screen.key( ui_key::del );
			check( page.confirming( ) );
			screen.key( ui_key::escape );
			check( !page.confirming( ) && screen.showing( ) );
			screen.key( ui_key::del );
			screen.key( ui_key::down );
			check( !page.confirming( ) );
			screen.key( ui_key::up );

			screen.key( ui_key::del );
			screen.key( ui_key::del );
			check( !page.confirming( ) && rig.lists( 4 ) && rig.marked( ) == 3 );
			check( !fs::exists( rig.path( rig_t::own, "2" ) ) && fs::exists( rig.path( rig_t::own, "1" ) ) );
			check( !rig.m_here.ours( 2 ) && rig.toasted( "Map deleted" ) && !rig.toasted( "folder" ) );

			return check.m_passed;
		}

		// the game's own maps stay: their folder opens instead, also for one that the client has too. it is away for that,
		// so no window opens here, and the page says so.
		bool test_delete_games( ) {
			rig_t rig;
			if( !rig.open( ) )
				return false;

			checks_t       check;
			const fs::path folder = fs::u8path( rig.m_folder.file( rig_t::game ) );
			const fs::path away   = fs::u8path( rig.m_folder.file( "away" ) );
			fs::rename( folder, away );

			for( const std::int32_t row : { 3, 4 } ) {
				rig.m_screen.mark( row );
				check( !rig.m_page.card( ).m_ours );
				rig.m_screen.request_delete( );
				rig.m_screen.request_delete( );
			}

			check( rig.m_client.toasts( ) == "The folder couldn't be opened\nThe folder couldn't be opened\n" );
			fs::rename( away, folder );

			check( rig.m_here.folder( 4 ) == rig.map_folder( rig_t::game, "4" ) );
			check( rig.m_here.folder( 5 ) == rig.map_folder( rig_t::game, "5" ) );

			// asked for by name, they are refused as well.
			check( !rig.m_here.delete_map( 4 ) && !rig.m_here.delete_map( 5 ) && !rig.m_here.delete_map( 6 ) );
			rig.m_here.remove( );
			check( fs::exists( rig.path( rig_t::game, "4" ) / "map4.bsp" ) );
			check( fs::exists( rig.path( rig_t::game, "5" ) / "map5.bsp" ) );
			check( fs::exists( rig.path( rig_t::own, "5" ) / "map5.bsp" ) );

			return check.m_passed;
		}

		// only the map and its picture go, and nothing outside the maps' own folders does.
		bool test_delete_files( ) {
			rig_t rig;
			rig.add_file( rig_t::own, "7", "map7.bsp", "map" );
			rig.add_file( rig_t::own, "7", "thumb1.jpg", "picture" );
			rig.add_file( rig_t::own, "7", "thumbs.jpg", "the player's" );
			rig.add_file( rig_t::own, "7", "notes.txt", "the player's" );
			rig.add_file( rig_t::own, "8/deeper", "map.bsp", "map" );

			const std::string own    = rig.m_folder.file( rig_t::own );
			const fs::path    folder = rig.path( rig_t::own, "7" );
			checks_t          check;

			for( const char* name : { "", "workshop/7", "workshop/7/", "workshop/7/../8/deeper/map", "workshop/8/deeper/map",
			                          "../workshop/7/map7", "workshop/../7/map7", "workshop\\7\\map7" } )
				check( !delete_map( own, name ) );

			check( fs::exists( folder / "map7.bsp" ) && fs::exists( rig.path( rig_t::own, "8/deeper" ) / "map.bsp" ) );

			check( delete_map( own, "workshop/7/map7" ) );
			check( !fs::exists( folder / "map7.bsp" ) && !fs::exists( folder / "thumb1.jpg" ) );
			check( fs::exists( folder / "thumbs.jpg" ) && fs::exists( folder / "notes.txt" ) );

			return check.m_passed;
		}

		bool test_mixed_case_extension( ) {
			rig_t rig;
			rig.add_file( rig_t::own, "7", "Chamber.BsP", "map" );
			rig.add_file( rig_t::own, "7", "thumb1.jpg", "picture" );
			const std::string own = rig.m_folder.file( rig_t::own );
			const std::string map = map_of_number( own, 7 );

			return map == "workshop/7/Chamber" && map_is_here( { }, own, map.c_str( ) ) && delete_map( own, map ) &&
			       !fs::exists( rig.path( rig_t::own, "7" ) );
		}

		constexpr test_t tests[]{
		    { "workshop delete own", test_delete_own },
		    { "workshop delete the game's", test_delete_games },
		    { "workshop mixed case extension", test_mixed_case_extension },
		    { "workshop delete files", test_delete_files },
		};
	}

	const add_tests_t add{ tests };
}

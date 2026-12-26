#include "tests.h"

#include "callback.h"
#include "events.h"
#include "game_state.h"
#include "screen_input.h"
#include "test_support.h"
#include "ui.h"
#include "workshop/local_maps.h"
#include "workshop/map_files.h"
#include "workshop/own_files.h"
#include "workshop/workshop_screen.h"

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <string>
#include <thread>
#include <utility>

// deleting workshop maps: the client's own go for good, the game's are never touched.
namespace p2sr::tests {
	namespace {
		using namespace workshop;
		namespace fs = std::filesystem;

		// the Workshop page over a game folder and the client's own, both with maps.
		struct rig_t {
			TempFolder     m_folder{ "workshop_delete" };
			Ui             m_ui;
			Events         m_events;
			game_state_t   m_state{ };
			WorkshopScreen m_screen;
			LocalMaps      m_maps;
			std::string    m_opened;  // folders shown in the file manager

			void add( const char* folder, const char* number, const char* file, const std::string& text ) {
				put_file( ( map_folder( folder, number ) / file ).u8string( ), text );
			}

			fs::path map_folder( const char* folder, const char* number ) const {
				return fs::u8path( m_folder.path( ) ) / folder / "maps/workshop" / number;
			}

			// maps 1 to 3 are the client's own, 4 is the game's and 5 in both places.
			bool start( ) {
				const std::string map = map_text( "{\n\"classname\" \"info_player_start\"\n}\n" );

				for( const char* number : { "1", "2", "3", "5" } ) {
					add( own, number, ( std::string{ "map" } + number + ".bsp" ).c_str( ), map );
					add( own, number, "thumb77.jpg", "picture" );
				}

				add( game, "4", "map4.bsp", map );
				add( game, "5", "map5.bsp", map );

				page_sources_t sources{ };
				sources.m_ui          = &m_ui;
				sources.m_events      = &m_events;
				sources.m_tick        = member_callback< &rig_t::tick >;
				sources.m_ask         = member_callback< &rig_t::m_maps, &LocalMaps::ask >;
				sources.m_find_file   = member_callback< &rig_t::m_maps, &LocalMaps::file >;
				sources.m_ours        = member_callback< &rig_t::m_maps, &LocalMaps::ours >;
				sources.m_delete      = member_callback< &rig_t::m_maps, &LocalMaps::delete_map >;
				sources.m_open_folder = member_callback< &rig_t::open_folder >;
				sources.m_download    = member_callback< &rig_t::download >;
				sources.m_context     = this;

				m_maps.install( m_screen, m_folder.file( game ), m_folder.file( "data" ) );

				if( !m_screen.install( sources ) || !m_screen.open( ) )
					return false;

				m_screen.show_list( list_t::on_this_pc );

				return frames_until( 5 );
			}

			void tick( float ) {
				m_maps.tick( );
			}

			bool download( const map_t& ) {
				return false;
			}

			bool open_folder( std::uint64_t id ) {
				m_opened += m_maps.folder( id ) + ";";
				return true;
			}

			// frames until the page lists this many maps.
			bool frames_until( std::size_t count ) {
				const auto deadline = std::chrono::steady_clock::now( ) + std::chrono::seconds( 10 );

				while( m_screen.map_count( ) != count && std::chrono::steady_clock::now( ) < deadline ) {
					m_events.dispatch( frame_event_t{ 0, 0.01f, &m_state } );
					std::this_thread::sleep_for( std::chrono::milliseconds( 1 ) );
				}

				return m_screen.map_count( ) == count;
			}

			std::uint64_t marked( ) const {
				const map_t* map = m_screen.map( m_screen.marked( ) );
				return map ? map->m_id : 0;
			}

			static constexpr const char* own{ "data/workshop" };
			static constexpr const char* game{ "portal2" };
		};

		// one of the client's own goes with its picture and folder, after a second press. the mark moves to the next one.
		bool test_delete_own( ) {
			rig_t rig;
			if( !rig.start( ) )
				return false;

			checks_t        check;
			WorkshopScreen& screen = rig.m_screen;
			screen.mark( 1 );
			check( rig.marked( ) == 2 && screen.card( ).m_ours );

			// Escape and another mark both take the question back.
			screen.key( ui_key::del );
			check( screen.confirming( ) );
			screen.key( ui_key::escape );
			check( !screen.confirming( ) && screen.showing( ) );
			screen.key( ui_key::del );
			screen.key( ui_key::down );
			check( !screen.confirming( ) );
			screen.key( ui_key::up );

			screen.key( ui_key::del );
			screen.key( ui_key::del );
			check( !screen.confirming( ) && rig.frames_until( 4 ) && rig.marked( ) == 3 );
			check( !fs::exists( rig.map_folder( rig_t::own, "2" ) ) && fs::exists( rig.map_folder( rig_t::own, "1" ) ) );
			check( !rig.m_maps.ours( 2 ) && rig.m_opened.empty( ) );

			return check.m_passed;
		}

		// the game's own maps stay: their folder opens instead, also for one that the client has too.
		bool test_delete_games( ) {
			rig_t rig;
			if( !rig.start( ) )
				return false;

			checks_t check;

			for( const std::int32_t row : { 3, 4 } ) {
				rig.m_screen.mark( row );
				check( !rig.m_screen.card( ).m_ours );
				rig.m_screen.request_delete( );
				rig.m_screen.request_delete( );
			}

			const std::string folder = rig.m_folder.file( rig_t::game ) + "/maps/workshop/";
			check( rig.m_opened == folder + "4;" + folder + "5;" );

			// asked for by name, they are refused as well.
			check( !rig.m_maps.delete_map( 4 ) && !rig.m_maps.delete_map( 5 ) && !rig.m_maps.delete_map( 6 ) );
			rig.m_maps.remove( );
			check( fs::exists( rig.map_folder( rig_t::game, "4" ) / "map4.bsp" ) );
			check( fs::exists( rig.map_folder( rig_t::game, "5" ) / "map5.bsp" ) );
			check( fs::exists( rig.map_folder( rig_t::own, "5" ) / "map5.bsp" ) );

			return check.m_passed;
		}

		// only the map and its picture go, and nothing outside the maps' own folders does.
		bool test_delete_files( ) {
			rig_t rig;
			rig.add( rig_t::own, "7", "map7.bsp", "map" );
			rig.add( rig_t::own, "7", "thumb1.jpg", "picture" );
			rig.add( rig_t::own, "7", "thumbs.jpg", "the player's" );
			rig.add( rig_t::own, "7", "notes.txt", "the player's" );
			rig.add( rig_t::own, "8/deeper", "map.bsp", "map" );

			const std::string own    = rig.m_folder.file( rig_t::own );
			const fs::path    folder = rig.map_folder( rig_t::own, "7" );
			checks_t          check;

			for( const char* name : { "", "workshop/7", "workshop/7/", "workshop/7/../8/deeper/map", "workshop/8/deeper/map",
			                          "../workshop/7/map7", "workshop/../7/map7", "workshop\\7\\map7" } )
				check( !delete_map( own, name ) );

			check( fs::exists( folder / "map7.bsp" ) && fs::exists( rig.map_folder( rig_t::own, "8/deeper" ) / "map.bsp" ) );

			check( delete_map( own, "workshop/7/map7" ) );
			check( !fs::exists( folder / "map7.bsp" ) && !fs::exists( folder / "thumb1.jpg" ) );
			check( fs::exists( folder / "thumbs.jpg" ) && fs::exists( folder / "notes.txt" ) );

			return check.m_passed;
		}

		bool test_mixed_case_extension( ) {
			rig_t rig;
			rig.add( rig_t::own, "7", "Chamber.BsP", "map" );
			rig.add( rig_t::own, "7", "thumb1.jpg", "picture" );
			const std::string own = rig.m_folder.file( rig_t::own );
			const std::string map = map_of_number( own, 7 );

			return map == "workshop/7/Chamber" && map_is_here( { }, own, map.c_str( ) ) && delete_map( own, map ) &&
			       !fs::exists( rig.map_folder( rig_t::own, "7" ) );
		}

		constexpr test_t tests[]{
		    { "workshop delete own", test_delete_own },
		    { "workshop delete the game's", test_delete_games },
		    { "workshop mixed case extension", test_mixed_case_extension },
		    { "workshop delete files", test_delete_files },
		};
	}

	test_table_t workshop_delete_tests( ) noexcept {
		return make_table( tests );
	}
}

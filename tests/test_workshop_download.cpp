#include "tests.h"

#include "bridge/search_paths.h"
#include "config.h"
#include "http.h"
#include "render/ui_image.h"
#include "workshop/map_download.h"
#include "workshop/own_files.h"
#include "workshop_test_support.h"

#include <chrono>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <string>

// the download of a workshop map into the client's own folder, over a stand-in for Steam's library.
namespace p2sr::tests {
	namespace {
		using namespace workshop;
		namespace fs = std::filesystem;

		using state_t = download_t::state_t;

		constexpr std::uint64_t large_number{ 17701406372586762058u };

		// the page's rig, with a map to download.
		struct rig_t : workshop_page_rig_t {
			fs::path    m_own{ fs::u8path( m_folder.file( own ) ) };
			map_t       m_map;
			std::string m_picture;  // what the picture server sends

			rig_t( ) {
				// a download an earlier session broke off.
				put_file( m_folder.file( "data/workshop/downloading/7.part" ), "half" );

				connect( );
				m_download.set_picture_transport( &send_picture, this );

				m_map.m_id   = large_number;
				m_map.m_name = "Solicitude";
				m_map.m_size = 5000;
			}

			~rig_t( ) {
				m_download.remove( );
			}

			// only the large copy.
			static os::http_response_t send_picture( void* context, const os::http_request_t& request ) {
				os::http_response_t response;
				if( std::string( request.m_url ).find( "imw=1920" ) == std::string::npos )
					return response;

				const std::string& file = static_cast< rig_t* >( context )->m_picture;
				request.m_sink( request.m_sink_context, file.data( ), file.size( ) );
				response.m_status = os::http_status_t::ok;

				return response;
			}

			download_t shown( ) const {
				download_t download{ };
				m_download.read( download );

				return download;
			}

			bool ends( ) {
				return frames_until( [ this ] { return shown( ).m_state != state_t::running; } );
			}

			// up to the point where Steam writes the file.
			bool to_the_write( ) {
				if( !m_download.start( m_map ) || !frames_until_asked( "fetch;" ) )
					return false;

				g_storage.answer( sdk::k_EResultOK, 5000, "mymaps/My Map.v2.bsp" );

				return frames_until_asked( "write;" );
			}

			bool part_left( ) const {
				const fs::path folder = m_own / "downloading";

				return fs::exists( folder ) && !fs::is_empty( folder );
			}
		};

		bool test_names( ) {
			checks_t check;
			check( own_map_name( 5, "mymaps/solicitude.bsp" ) == "workshop/5/solicitude" );
			check( own_map_name( 5, "mymaps/My Map.v2.BSP" ) == "workshop/5/My_Map_v2" );

			// nothing leaves the folder, ends a command or opens a device.
			check( own_map_name( 5, "../../cfg/autoexec.cfg" ) == "workshop/5/autoexec_cfg" );
			check( own_map_name( 5, "..\\..\\x\";quit;.bsp" ) == "workshop/5/x__quit_" );
			check( own_map_name( 5, "C:evil.bsp" ) == "workshop/5/C_evil" );
			check( own_map_name( 5, ".." ) == "workshop/5/__" );
			check( own_map_name( 5, "CON.bsp" ) == "workshop/5/map" && own_map_name( 5, "lpt1.bsp" ) == "workshop/5/map" );
			check( own_map_name( 5, "" ) == "workshop/5/map" && own_map_name( 5, "folder/" ) == "workshop/5/map" );

			// the engine's server keeps 63 characters.
			const std::string longest = own_map_name( large_number, std::string( 200, 'a' ) );
			check( longest.size( ) == 63 );

			return check.m_passed;
		}

		bool test_whole_download( ) {
			checks_t check;
			rig_t    rig;

			check( rig.m_download.start( rig.m_map ) && !rig.m_download.start( rig.m_map ) );
			check( rig.frames_until_asked( "fetch;" ) && rig.shown( ).m_received == 0 && rig.shown( ).m_total == 5000 );

			// Steam tells how far it is.
			g_storage.m_received = 300;
			g_storage.m_total    = 1250;
			rig.frame( MapDownload::look_seconds );
			check( rig.shown( ).m_received == 1200 && rig.shown( ).m_total == 5000 );

			g_storage.answer( sdk::k_EResultOK, 5000, "mymaps/My Map.bsp" );
			check( rig.frames_until_asked( "write;" ) && rig.shown( ).m_received == 5000 );

			// it writes the file, and lets go of its own.
			std::string bytes = make_bsp( "info_player_start" );
			bytes.resize( 5000 );
			put_file( g_storage.m_place, bytes );
			g_storage.answer( sdk::k_EResultOK );
			check( rig.ends( ) && rig.shown( ).m_state == state_t::done );
			check( g_storage.m_log == "fetch;write;close;" );

			const std::string file = "workshop/" + std::to_string( large_number ) + "/My_Map";
			check( waits_until( [ &rig ] { return rig.here_now( large_number ); } ) );
			check( rig.m_here.file( large_number ) == file && rig.shown( ).m_file == file );
			check( fs::file_size( rig.m_own / "maps" / ( file + ".bsp" ) ) == 5000 && !rig.part_left( ) );

			// nothing runs any more, and the next one may start.
			check( rig.frame_listeners( ) == 0 && rig.m_download.start( rig.m_map ) );

			return check.m_passed;
		}

		// the map's picture is saved beside it as the game would, and one that can't be shown is left out.
		bool test_picture_download( ) {
			checks_t check;

			const std::uint8_t pixel[ 4 ]{ };
			const std::string  picture = encode_png( pixel, 1, 1, sizeof( pixel ) );

			for( const std::string& sent : { picture, std::string{ "not a picture" } } ) {
				rig_t rig;
				rig.m_picture       = sent;
				rig.m_map.m_item    = 77;
				rig.m_map.m_picture = "https://images.steamusercontent.com/ugc/1/";
				check( rig.to_the_write( ) );

				put_file( g_storage.m_place, map_bytes( 5000 ) );
				g_storage.answer( sdk::k_EResultOK );
				check( rig.ends( ) && rig.shown( ).m_state == state_t::done && !rig.part_left( ) );

				const fs::path folder = rig.m_own / "maps/workshop" / std::to_string( large_number );
				check( fs::exists( folder / "My_Map_v2.bsp" ) && fs::exists( folder / "thumb77.jpg" ) == ( sent == picture ) );

				// what makes room for a newer map takes the picture along.
				keep_within( rig.m_own.u8string( ), 1, "workshop/9/map", "" );
				check( !fs::exists( folder ) );
			}

			return check.m_passed;
		}

		// what Steam wrote, and what the player then reads.
		bool refused( const std::string& bytes, const char* problem ) {
			rig_t rig;
			if( !rig.to_the_write( ) )
				return false;

			put_file( g_storage.m_place, bytes );
			g_storage.answer( sdk::k_EResultOK );

			const bool ended = rig.ends( );
			const bool clean = !fs::exists( rig.m_own / "maps" ) && !rig.shown( ).m_file[ 0 ];
			rig.m_download.remove( );

			if( ended && clean && !rig.part_left( ) )
				return true;

			std::printf( "not refused: %s\n", problem );
			return false;
		}

		bool test_refused( ) {
			checks_t check;
			check( refused( map_bytes( 4000 ), "too short" ) );
			check( refused( "PK\x03\x04" + std::string( 4996, 'x' ), "a zip" ) );
			check( refused( map_bytes( 5000, 99 ), "another engine's map" ) );

			// Steam says no, at once and at the end.
			rig_t rig;
			check( rig.m_download.start( rig.m_map ) && rig.frames_until_asked( "fetch;" ) );
			g_storage.answer( 2 );
			check( rig.ends( ) && rig.shown( ).m_state == state_t::failed );

			g_storage.m_log.clear( );
			check( rig.to_the_write( ) );
			g_storage.answer( 2 );
			check( rig.ends( ) && rig.shown( ).m_state == state_t::failed );

			// a folder the game can't open: nothing is asked of Steam.
			g_storage.m_log.clear( );
			SearchPaths& paths = rig.m_client.client( ).game( ).search_paths( );
			paths.connect( nullptr );
			check( rig.m_download.start( rig.m_map ) && rig.shown( ).m_state == state_t::failed );
			check( rig.shown( ).m_problem[ 0 ] != '\0' && g_storage.m_log.empty( ) );
			paths.connect( rig.m_files.files( ) );

			// no room, and no Steam.
			rig.m_map.m_size = INT64_MAX / 2;
			check( rig.m_download.start( rig.m_map ) && rig.ends( ) );
			check( std::strstr( rig.shown( ).m_problem, "free space" ) != nullptr );

			g_storage.m_there = false;
			check( !rig.m_download.start( rig.m_map ) );

			return check.m_passed;
		}

		bool test_cancel( ) {
			checks_t check;
			rig_t    rig;

			// while Steam downloads: at once.
			check( rig.m_download.start( rig.m_map ) && rig.frames_until_asked( "fetch;" ) );
			rig.m_download.cancel( );
			check( !g_storage.m_waiting && rig.shown( ).m_state == state_t::none );
			check( rig.frame_listeners( ) == 0 );

			// while it writes: the same map again waits until Steam is done, and the file goes.
			g_storage.m_log.clear( );
			check( rig.to_the_write( ) );
			rig.m_download.cancel( );
			check( rig.shown( ).m_state == state_t::none && rig.m_download.start( rig.m_map ) );
			g_storage.m_log.clear( );
			rig.frame( );
			check( g_storage.m_log.empty( ) && rig.shown( ).m_state == state_t::running );

			put_file( g_storage.m_place, map_bytes( 5000 ) );
			g_storage.answer( sdk::k_EResultOK );
			check( rig.frames_until_asked( "fetch;" ) && !rig.part_left( ) );

			// and nothing at all is left once that one is cancelled too.
			rig.m_download.cancel( );
			rig.m_download.remove( );
			check( !rig.part_left( ) && !fs::exists( rig.m_own / "maps" ) );

			return check.m_passed;
		}

		// Steam takes longer than another map waits: both files are apart, and the late one goes too.
		bool test_late_write( ) {
			checks_t check;
			rig_t    rig;

			check( rig.to_the_write( ) );
			const fs::path late = fs::u8path( g_storage.m_place );
			rig.m_download.cancel( );

			// alone, it waits for Steam however long that takes.
			rig.frame( MapDownload::drop_seconds + 1.0f );
			check( rig.frame_listeners( ) == 1 );

			g_storage.m_log.clear( );
			check( rig.m_download.start( rig.m_map ) );
			rig.frame( 0.0f );
			check( rig.frames_until_asked( "fetch;" ) );
			put_file( late.u8string( ), map_bytes( 5000 ) );

			g_storage.answer( sdk::k_EResultOK, 5000, "mymaps/My Map.bsp" );
			check( rig.frames_until_asked( "write;" ) && fs::u8path( g_storage.m_place ) != late );
			put_file( g_storage.m_place, map_bytes( 5000 ) );
			g_storage.answer( sdk::k_EResultOK );
			check( rig.ends( ) && rig.shown( ).m_state == state_t::done );

			// the next download starts with a clean folder.
			g_storage.m_log.clear( );
			check( rig.m_download.start( rig.m_map ) && rig.frames_until_asked( "fetch;" ) && !fs::exists( late ) );

			return check.m_passed;
		}

		// a map of 1000 bytes, last played this many hours ago.
		fs::path own_map( const rig_t& rig, int number, int hours ) {
			const fs::path path = rig.m_own / "maps" / "workshop" / std::to_string( number ) / "map.bsp";
			put_file( path.u8string( ), map_bytes( 1000 ) );
			fs::last_write_time( path, fs::file_time_type::clock::now( ) - std::chrono::hours{ hours } );

			return path;
		}

		bool test_size_limit( ) {
			checks_t       check;
			rig_t          rig;
			const fs::path oldest  = own_map( rig, 1, 40 );
			const fs::path played  = own_map( rig, 2, 30 );
			const fs::path newer   = own_map( rig, 3, 20 );
			const fs::path running = own_map( rig, 4, 50 );

			// one that was played again is the newest.
			mark_played( rig.m_own.u8string( ), "workshop/2/map" );
			keep_within( rig.m_own.u8string( ), 3000, "workshop/9/map", "workshop/4/MAP" );
			check( !fs::exists( oldest.parent_path( ) ) );
			check( fs::exists( played ) && fs::exists( newer ) && fs::exists( running ) );

			// the running map and the new one stay, however little they may take.
			keep_within( rig.m_own.u8string( ), 1, "workshop/3/map", "workshop/4/map" );
			check( !fs::exists( played ) && fs::exists( newer ) && fs::exists( running ) );

			return check.m_passed;
		}

		// -- where the game finds them --

		bool test_search_path( ) {
			fake_files_t::log( );

			checks_t     check;
			fake_files_t files;
			SearchPaths  paths;
			game_state_t state{ };
			check( !paths.use_workshop( "maps" ) );

			// in at the game's own maps, once.
			paths.connect( files.files( ) );
			check( paths.use_workshop( "maps" ) && paths.use_workshop( "maps" ) && fake_files_t::log( ) == "+maps GAME;" );
			check( !paths.use_workshop( "" ) && !paths.use_workshop( std::string( 300, 'a' ).c_str( ) ) );

			// out with a coop session's lobby, and in after it, but not while a map loads.
			paths.set_coop_session( true );
			check( fake_files_t::log( ) == "-maps GAME;" );
			state.m_loading = true;
			paths.follow( state, false );
			paths.set_coop_session( false );
			check( fake_files_t::log( ).empty( ) );
			state.m_loading = false;
			paths.follow( state, false );
			check( fake_files_t::log( ) == "+maps GAME;" );

			// split screen: out with the load, and still out in its map.
			paths.load_began( "mp_coop_doors", true );
			check( fake_files_t::log( ) == "-maps GAME;" );
			state.m_splitscreen = true;
			paths.follow( state, false );
			copy_text( state.m_map, "mp_coop_doors" );
			paths.follow( state, false );
			paths.load_ended( );
			check( fake_files_t::log( ).empty( ) );

			// from there to a coop workshop map: in with its load, and it stays through a restart, when no map is known.
			paths.load_began( "workshop/5/map", false );
			check( fake_files_t::log( ) == "+maps GAME;" );
			copy_text( state.m_map, "workshop/5/map" );
			paths.follow( state, false );
			paths.load_ended( );
			state.m_map[ 0 ] = '\0';
			paths.follow( state, false );
			check( fake_files_t::log( ).empty( ) );

			// and out again with an official one.
			copy_text( state.m_map, "mp_coop_race_2" );
			paths.follow( state, false );
			check( fake_files_t::log( ) == "-maps GAME;" );

			// a change of level from there finds the map before its load begins.
			paths.change_level( "mp_coop_doors" );
			check( fake_files_t::log( ).empty( ) );
			paths.change_level( "workshop/5/map" );
			paths.follow( state, false );
			paths.load_began( "workshop/5/map", false );
			paths.follow( state, false );
			check( fake_files_t::log( ) == "+maps GAME;" );
			paths.load_began( "mp_coop_doors", true );
			check( fake_files_t::log( ) == "-maps GAME;" );
			state.m_map[ 0 ]    = '\0';
			state.m_splitscreen = false;
			paths.follow( state, true );
			check( fake_files_t::log( ) == "+maps GAME;" );

			// a coop map that couldn't load.
			paths.load_began( "mp_coop_doors", true );
			paths.follow( state, true );
			check( fake_files_t::log( ) == "-maps GAME;+maps GAME;" );

			// a savestate's own list has it or not: out and in again.
			paths.savestate_loaded( );
			check( fake_files_t::log( ) == "-maps GAME;+maps GAME;" );

			// the other two folders have ids of their own.
			check( paths.record_into( "demos" ) && paths.record_into( "demos" ) && fake_files_t::log( ) == "+demos P2SR_DEMOS;" );
			check( paths.record_into( "others" ) && fake_files_t::log( ) == "-demos P2SR_DEMOS;+others P2SR_DEMOS;" );
			check( paths.save_into( "saves" ) && fake_files_t::log( ) == "+saves P2SR_SAVES;" );
			paths.remove( );
			check( fake_files_t::log( ) == "-others P2SR_DEMOS;-saves P2SR_SAVES;-maps GAME;" );

			return check.m_passed;
		}

		constexpr test_t tests[]{
		    { "workshop search path", test_search_path },
		    { "workshop download names", test_names },
		    { "workshop download whole", test_whole_download },
		    { "workshop download picture", test_picture_download },
		    { "workshop download refused", test_refused },
		    { "workshop download cancelled", test_cancel },
		    { "workshop download late write", test_late_write },
		    { "workshop download size limit", test_size_limit },
		};
	}

	const add_tests_t add{ tests };
}

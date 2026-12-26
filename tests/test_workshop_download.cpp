#include "tests.h"

#include "events.h"
#include "game_state.h"
#include "http.h"
#include "abi.h"
#include "bridge/search_paths.h"
#include "render/ui_image.h"
#include "test_support.h"
#include "text.h"
#include "workshop/map_download.h"
#include "workshop/own_files.h"

#include <chrono>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <thread>
#include <utility>

// the download of a workshop map into the client's own folder, over a stand-in for Steam's library.
namespace p2sr::tests {
	namespace {
		using namespace workshop;
		namespace fs = std::filesystem;

		using result_t = sdk::RemoteStorageDownloadUGCResult_t;
		using state_t  = download_t::state_t;

		constexpr std::uint64_t large_number{ 17701406372586762058u };

		std::string map_bytes( std::size_t size, char version = 21 ) {
			std::string bytes( size, 'x' );
			bytes.replace( 0, 8, std::string{ "VBSP" } + version + std::string( 3, '\0' ) );

			return bytes;
		}

		void write_bytes( const fs::path& path, const std::string& bytes ) {
			fs::create_directories( path.parent_path( ) );
			std::ofstream{ path, std::ios::binary } << bytes;
		}

		// Steam's library, as far as a download uses it.
		struct fake_steam_t {
			sdk::CCallbackBase* m_waiting{ };
			std::uint64_t       m_call{ };
			std::string         m_place;
			std::string         m_log;
			std::int32_t        m_received{ };
			std::int32_t        m_total{ };
			bool                m_there{ true };

			// like Steam's own, it takes the entry off once its Run is over.
			void answer( std::int32_t result, std::int32_t size = 0, const char* name = "" ) {
				result_t answer{ };
				answer.m_eResult      = result;
				answer.m_nSizeInBytes = size;
				copy_text( answer.m_pchFileName, name );

				if( m_waiting )
					m_waiting->Run( &answer, false, m_call );

				m_waiting = nullptr;
			}
		};

		fake_steam_t g_steam;

		sdk::ISteamRemoteStorage* storage( ) {
			static char object{ };

			return g_steam.m_there ? reinterpret_cast< sdk::ISteamRemoteStorage* >( &object ) : nullptr;
		}

		std::uint64_t fetch( sdk::ISteamRemoteStorage*, std::uint64_t, std::uint32_t ) {
			g_steam.m_log += "fetch;";

			return ++g_steam.m_call;
		}

		bool progress( sdk::ISteamRemoteStorage*, std::uint64_t, std::int32_t* received, std::int32_t* total ) {
			*received = g_steam.m_received;
			*total    = g_steam.m_total;

			return g_steam.m_total != 0;
		}

		std::uint64_t write( sdk::ISteamRemoteStorage*, std::uint64_t, const char* place, std::uint32_t ) {
			g_steam.m_log += "write;";
			g_steam.m_place = place;

			return ++g_steam.m_call;
		}

		std::int32_t read( sdk::ISteamRemoteStorage*, std::uint64_t, void*, std::int32_t size, std::uint32_t,
		                   std::int32_t action ) {
			g_steam.m_log += size == 0 && action == sdk::ugc_read_close ? "close;" : "read;";

			return 0;
		}

		void wait_for( sdk::CCallbackBase* callback, std::uint64_t ) {
			g_steam.m_waiting = callback;
		}

		void forget( sdk::CCallbackBase*, std::uint64_t ) {
			g_steam.m_waiting = nullptr;
		}

		struct rig_t {
			fs::path      m_folder;
			Events        m_events;
			game_state_t  m_state{ };
			map_t         m_map;
			std::string   m_arrived;
			std::uint64_t m_limit{ 1 << 20 };
			bool          m_usable{ true };
			std::string   m_picture;  // what the picture server sends
			MapDownload   m_download;

			explicit rig_t( const char* name ) : m_folder( fs::temp_directory_path( ) / "p2sr-tests" / name ) {
				g_steam = { };
				fs::remove_all( m_folder );

				// a download an earlier session broke off.
				write_bytes( m_folder / "downloading" / "7.part", "half" );

				MapDownload::sources_t sources{ };
				sources.m_events  = &m_events;
				sources.m_folder  = m_folder.u8string( );
				sources.m_context = this;
				sources.m_usable  = []( void* context ) { return static_cast< rig_t* >( context )->m_usable; };
				sources.m_limit   = []( void* context ) { return static_cast< rig_t* >( context )->m_limit; };
				sources.m_arrived = []( void* context, const map_t& map ) {
					static_cast< rig_t* >( context )->m_arrived = map.m_file;
				};
				m_download.install( sources );

				download_functions_t steam;
				steam.m_storage  = &storage;
				steam.m_fetch    = &fetch;
				steam.m_progress = &progress;
				steam.m_write    = &write;
				steam.m_read     = &read;
				steam.m_add      = &wait_for;
				steam.m_remove   = &forget;
				m_download.connect( steam );
				m_download.set_picture_transport( &send_picture, this );

				m_map.m_id   = large_number;
				m_map.m_name = "Solicitude";
				m_map.m_size = 5000;
			}

			static os::http_response_t send_picture( void* context, const os::http_request_t& request ) {
				const std::string& file = static_cast< rig_t* >( context )->m_picture;
				request.m_sink( request.m_sink_context, file.data( ), file.size( ) );

				os::http_response_t response;
				response.m_status = os::http_status_t::ok;

				return response;
			}

			~rig_t( ) {
				m_download.remove( );
				std::error_code error;
				fs::remove_all( m_folder, error );
			}

			download_t shown( ) const {
				download_t download{ };
				m_download.read( download );

				return download;
			}

			void frame( float seconds = 0.5f ) {
				m_events.dispatch( frame_event_t{ 1, seconds, &m_state } );
			}

			// frames until Steam was asked for this, or the download ended.
			bool frames_until( const char* asked ) {
				for( int tries = 0; tries < 400; ++tries ) {
					frame( 0.01f );

					const bool ended = shown( ).m_state != state_t::running;
					if( asked ? g_steam.m_log.find( asked ) != std::string::npos : ended )
						return true;

					std::this_thread::sleep_for( std::chrono::milliseconds{ 5 } );
				}

				return false;
			}

			// up to the point where Steam writes the file.
			bool to_the_write( ) {
				if( !m_download.start( m_map ) || !frames_until( "fetch;" ) )
					return false;

				g_steam.answer( sdk::result_ok, 5000, "mymaps/My Map.v2.bsp" );

				return frames_until( "write;" );
			}

			bool part_left( ) const {
				const fs::path folder = m_folder / "downloading";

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
			rig_t    rig{ "workshop-download" };

			check( rig.m_download.start( rig.m_map ) && !rig.m_download.start( rig.m_map ) );
			check( rig.frames_until( "fetch;" ) && rig.shown( ).m_received == 0 && rig.shown( ).m_total == 5000 );

			// Steam tells how far it is.
			g_steam.m_received = 300;
			g_steam.m_total    = 1250;
			rig.frame( );
			check( rig.shown( ).m_received == 1200 && rig.shown( ).m_total == 5000 );

			g_steam.answer( sdk::result_ok, 5000, "mymaps/My Map.bsp" );
			check( rig.frames_until( "write;" ) && rig.shown( ).m_received == 5000 );

			// it writes the file, and lets go of its own.
			write_bytes( fs::u8path( g_steam.m_place ), map_bytes( 5000 ) );
			g_steam.answer( sdk::result_ok );
			check( rig.frames_until( nullptr ) && rig.shown( ).m_state == state_t::done );
			check( g_steam.m_log == "fetch;write;close;" );

			const std::string file = "workshop/" + std::to_string( large_number ) + "/My_Map";
			check( rig.m_arrived == file && rig.shown( ).m_file == file );
			check( fs::file_size( rig.m_folder / "maps" / ( file + ".bsp" ) ) == 5000 && !rig.part_left( ) );

			// nothing runs any more, and the next one may start.
			check( rig.m_events.listener_count( event_t::frame ) == 0 && rig.m_download.start( rig.m_map ) );

			return check.m_passed;
		}

		// the map's picture is saved beside it as the game would, and one that can't be shown is left out.
		bool test_picture_download( ) {
			checks_t check;

			const std::uint8_t pixel[ 4 ]{ };
			const std::string  picture = encode_png( pixel, 1, 1, sizeof( pixel ) );

			for( const std::string& sent : { picture, std::string{ "not a picture" } } ) {
				rig_t rig{ "workshop-picture" };
				rig.m_picture       = sent;
				rig.m_map.m_item    = 77;
				rig.m_map.m_picture = "https://images.steamusercontent.com/ugc/1/";
				check( rig.to_the_write( ) );

				write_bytes( fs::u8path( g_steam.m_place ), map_bytes( 5000 ) );
				g_steam.answer( sdk::result_ok );
				check( rig.frames_until( nullptr ) && rig.shown( ).m_state == state_t::done && !rig.part_left( ) );

				const fs::path folder = rig.m_folder / "maps/workshop" / std::to_string( large_number );
				check( fs::exists( folder / "My_Map_v2.bsp" ) && fs::exists( folder / "thumb77.jpg" ) == ( sent == picture ) );

				// what makes room for a newer map takes the picture along.
				keep_within( rig.m_folder.u8string( ), 1, "workshop/9/map", "" );
				check( !fs::exists( folder ) );
			}

			return check.m_passed;
		}

		// what Steam wrote, and what the player then reads.
		bool refused( const std::string& bytes, const char* problem ) {
			rig_t rig{ "workshop-refused" };
			if( !rig.to_the_write( ) )
				return false;

			write_bytes( fs::u8path( g_steam.m_place ), bytes );
			g_steam.answer( sdk::result_ok );

			const bool ended = rig.frames_until( nullptr );
			const bool clean = !fs::exists( rig.m_folder / "maps" ) && rig.m_arrived.empty( );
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
			rig_t rig{ "workshop-failed" };
			check( rig.m_download.start( rig.m_map ) && rig.frames_until( "fetch;" ) );
			g_steam.answer( 2 );
			check( rig.frames_until( nullptr ) && rig.shown( ).m_state == state_t::failed );

			g_steam.m_log.clear( );
			check( rig.to_the_write( ) );
			g_steam.answer( 2 );
			check( rig.frames_until( nullptr ) && rig.shown( ).m_state == state_t::failed );

			// a folder the game can't open: nothing is asked of Steam.
			g_steam.m_log.clear( );
			rig.m_usable = false;
			check( rig.m_download.start( rig.m_map ) && rig.shown( ).m_state == state_t::failed );
			check( rig.shown( ).m_problem[ 0 ] != '\0' && g_steam.m_log.empty( ) );
			rig.m_usable = true;

			// no room, and no Steam.
			rig.m_map.m_size = INT64_MAX / 2;
			check( rig.m_download.start( rig.m_map ) && rig.frames_until( nullptr ) );
			check( std::strstr( rig.shown( ).m_problem, "free space" ) != nullptr );

			g_steam.m_there = false;
			check( !rig.m_download.start( rig.m_map ) );

			return check.m_passed;
		}

		bool test_cancel( ) {
			checks_t check;
			rig_t    rig{ "workshop-cancel" };

			// while Steam downloads: at once.
			check( rig.m_download.start( rig.m_map ) && rig.frames_until( "fetch;" ) );
			rig.m_download.cancel( );
			check( !g_steam.m_waiting && rig.shown( ).m_state == state_t::none );
			check( rig.m_events.listener_count( event_t::frame ) == 0 );

			// while it writes: the same map again waits until Steam is done, and the file goes.
			g_steam.m_log.clear( );
			check( rig.to_the_write( ) );
			rig.m_download.cancel( );
			check( rig.shown( ).m_state == state_t::none && rig.m_download.start( rig.m_map ) );
			g_steam.m_log.clear( );
			rig.frame( );
			check( g_steam.m_log.empty( ) && rig.shown( ).m_state == state_t::running );

			write_bytes( fs::u8path( g_steam.m_place ), map_bytes( 5000 ) );
			g_steam.answer( sdk::result_ok );
			check( rig.frames_until( "fetch;" ) && !rig.part_left( ) );

			// and nothing at all is left once that one is cancelled too.
			rig.m_download.cancel( );
			rig.m_download.remove( );
			check( !rig.part_left( ) && !fs::exists( rig.m_folder / "maps" ) );

			return check.m_passed;
		}

		// Steam takes longer than another map waits: both files are apart, and the late one goes too.
		bool test_late_write( ) {
			checks_t check;
			rig_t    rig{ "workshop-late" };

			check( rig.to_the_write( ) );
			const fs::path late = fs::u8path( g_steam.m_place );
			rig.m_download.cancel( );

			// alone, it waits for Steam however long that takes.
			rig.frame( MapDownload::drop_seconds + 1.0f );
			check( rig.m_events.listener_count( event_t::frame ) == 1 );

			g_steam.m_log.clear( );
			check( rig.m_download.start( rig.m_map ) );
			rig.frame( 0.0f );
			check( rig.frames_until( "fetch;" ) );
			write_bytes( late, map_bytes( 5000 ) );

			g_steam.answer( sdk::result_ok, 5000, "mymaps/My Map.bsp" );
			check( rig.frames_until( "write;" ) && fs::u8path( g_steam.m_place ) != late );
			write_bytes( fs::u8path( g_steam.m_place ), map_bytes( 5000 ) );
			g_steam.answer( sdk::result_ok );
			check( rig.frames_until( nullptr ) && rig.shown( ).m_state == state_t::done );

			// the next download starts with a clean folder.
			g_steam.m_log.clear( );
			check( rig.m_download.start( rig.m_map ) && rig.frames_until( "fetch;" ) && !fs::exists( late ) );

			return check.m_passed;
		}

		// a map of 1000 bytes, last played this many hours ago.
		fs::path own_map( const rig_t& rig, int number, int hours ) {
			const fs::path path = rig.m_folder / "maps" / "workshop" / std::to_string( number ) / "map.bsp";
			write_bytes( path, map_bytes( 1000 ) );
			fs::last_write_time( path, fs::file_time_type::clock::now( ) - std::chrono::hours{ hours } );

			return path;
		}

		bool test_size_limit( ) {
			checks_t       check;
			rig_t          rig{ "workshop-limit" };
			const fs::path oldest  = own_map( rig, 1, 40 );
			const fs::path played  = own_map( rig, 2, 30 );
			const fs::path newer   = own_map( rig, 3, 20 );
			const fs::path running = own_map( rig, 4, 50 );

			// one that was played again is the newest.
			mark_played( rig.m_folder.u8string( ), "workshop/2/map" );
			keep_within( rig.m_folder.u8string( ), 3000, "workshop/9/map", "workshop/4/MAP" );
			check( !fs::exists( oldest.parent_path( ) ) );
			check( fs::exists( played ) && fs::exists( newer ) && fs::exists( running ) );

			// the running map and the new one stay, however little they may take.
			keep_within( rig.m_folder.u8string( ), 1, "workshop/3/map", "workshop/4/map" );
			check( !fs::exists( played ) && fs::exists( newer ) && fs::exists( running ) );

			return check.m_passed;
		}

		// -- where the game finds them --

		// the game's file system, as far as the search paths use it: what was added and taken out, in order.
		struct fake_files_t {
			void** m_vtable;

			static inline std::string g_log;

			static void __fastcall AddSearchPath( void*, __edx, const char* path, const char* id, sdk::SearchPathAdd_t place ) {
				g_log += std::string{ place == sdk::PATH_ADD_TO_TAIL ? "+" : "head " } + path + ' ' + id + ';';
			}

			static bool __fastcall RemoveSearchPath( void*, __edx, const char* path, const char* id ) {
				g_log += std::string{ "-" } + path + ' ' + id + ';';
				return true;
			}
		};

		// what was logged since the last call.
		std::string logged( ) {
			return std::exchange( fake_files_t::g_log, { } );
		}

		bool test_search_path( ) {
			void* table[ 12 ]{ };
			table[ 10 ] = reinterpret_cast< void* >( &fake_files_t::AddSearchPath );
			table[ 11 ] = reinterpret_cast< void* >( &fake_files_t::RemoveSearchPath );
			fake_files_t files{ table };

			checks_t     check;
			SearchPaths  paths;
			game_state_t state{ };
			check( !paths.use_workshop( "maps" ) );

			// in at the game's own maps, once.
			paths.connect( reinterpret_cast< sdk::IFileSystem* >( &files ) );
			check( paths.use_workshop( "maps" ) && paths.use_workshop( "maps" ) && logged( ) == "+maps GAME;" );
			check( !paths.use_workshop( "" ) && !paths.use_workshop( std::string( 300, 'a' ).c_str( ) ) );

			// out with a coop session's lobby, and in after it, but not while a map loads.
			paths.set_coop_session( true );
			check( logged( ) == "-maps GAME;" );
			state.m_loading = true;
			paths.follow( state, false );
			paths.set_coop_session( false );
			check( logged( ).empty( ) );
			state.m_loading = false;
			paths.follow( state, false );
			check( logged( ) == "+maps GAME;" );

			// split screen: out with the load, and still out in its map.
			paths.load_began( "mp_coop_doors", true );
			check( logged( ) == "-maps GAME;" );
			state.m_splitscreen = true;
			paths.follow( state, false );
			copy_text( state.m_map, "mp_coop_doors" );
			paths.follow( state, false );
			paths.load_ended( );
			check( logged( ).empty( ) );

			// from there to a coop workshop map: in with its load, and it stays through a restart, when no map is known.
			paths.load_began( "workshop/5/map", false );
			check( logged( ) == "+maps GAME;" );
			copy_text( state.m_map, "workshop/5/map" );
			paths.follow( state, false );
			paths.load_ended( );
			state.m_map[ 0 ] = '\0';
			paths.follow( state, false );
			check( logged( ).empty( ) );

			// and out again with an official one.
			copy_text( state.m_map, "mp_coop_race_2" );
			paths.follow( state, false );
			check( logged( ) == "-maps GAME;" );

			// a change of level from there finds the map before its load begins.
			paths.change_level( "mp_coop_doors" );
			check( logged( ).empty( ) );
			paths.change_level( "workshop/5/map" );
			paths.follow( state, false );
			paths.load_began( "workshop/5/map", false );
			paths.follow( state, false );
			check( logged( ) == "+maps GAME;" );
			paths.load_began( "mp_coop_doors", true );
			check( logged( ) == "-maps GAME;" );
			state.m_map[ 0 ]    = '\0';
			state.m_splitscreen = false;
			paths.follow( state, true );
			check( logged( ) == "+maps GAME;" );

			// a coop map that couldn't load.
			paths.load_began( "mp_coop_doors", true );
			paths.follow( state, true );
			check( logged( ) == "-maps GAME;+maps GAME;" );

			// a savestate's own list has it or not: out and in again.
			paths.savestate_loaded( );
			check( logged( ) == "-maps GAME;+maps GAME;" );

			// the other two folders have ids of their own.
			check( paths.record_into( "demos" ) && paths.record_into( "demos" ) && logged( ) == "+demos P2SR_DEMOS;" );
			check( paths.record_into( "others" ) && logged( ) == "-demos P2SR_DEMOS;+others P2SR_DEMOS;" );
			check( paths.save_into( "saves" ) && logged( ) == "+saves P2SR_SAVES;" );
			paths.remove( );
			check( logged( ) == "-others P2SR_DEMOS;-saves P2SR_SAVES;-maps GAME;" );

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

	test_table_t workshop_download_tests( ) noexcept {
		return make_table( tests );
	}
}

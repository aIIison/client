#include "tests.h"

#include "callback.h"
#include "events.h"
#include "fake_game/fake_display.h"
#include "fake_game/test_client.h"
#include "http.h"
#include "load_hooks.h"
#include "loading/loading_screen.h"
#include "menus/chamber_backdrop.h"
#include "menus/game_pictures.h"
#include "render/ui_image.h"
#include "render/ui_images.h"
#include "shown.h"
#include "test_support.h"
#include "text.h"
#include "ui.h"
#include "workshop/map_files.h"
#include "workshop/map_picture.h"
#include "workshop/workshop_pictures.h"
#include "workshop_test_support.h"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <string>
#include <thread>
#include <utility>
#include <vector>

// the maps' pictures as backgrounds: behind the Workshop page and on the loading screen.
namespace p2sr::tests {
	namespace {
		using namespace workshop;

		constexpr const char* server_address{ "https://images.steamusercontent.com/ugc/" };

		// a PNG file of one grey.
		std::string plain_picture( std::int32_t width, std::int32_t height, std::uint8_t grey ) {
			const auto                        pixels = static_cast< std::size_t >( width ) * static_cast< std::size_t >( height );
			const std::vector< std::uint8_t > rows( pixels * 4, grey );

			return encode_png( rows.data( ), width, height, static_cast< std::size_t >( width ) * 4 );
		}

		// opaque. what is light is dimmed, so text over an all white picture still reads.
		bool test_picture_behind( ) {
			checks_t check;

			for( const auto& [ grey, expected ] : { std::pair{ 40, 40 }, std::pair{ 102, 102 }, std::pair{ 255, 153 } } ) {
				const std::string file = plain_picture( 640, 400, static_cast< std::uint8_t >( grey ) );

				picture_sizes_t sizes;
				check( read_picture( file, sizes ) == false );  // a side over a row's limit

				image_t behind;
				check( read_behind( file, behind ) );
				check( behind.m_pixels[ 0 ] == expected && behind.m_pixels[ 2 ] == expected && behind.m_pixels[ 3 ] == 255 );
			}

			return check.m_passed;
		}

		// 16:9 out of the picture's middle, never larger than it is.
		bool test_behind_size( ) {
			struct case_t {
				std::int32_t m_width;
				std::int32_t m_height;
				std::int32_t m_expected_width;
				std::int32_t m_expected_height;
			};

			constexpr case_t cases[]{
			    { 555, 312, 554, 311 },  // what the game's own editor makes
			    { 390, 390, 390, 219 },
			    { 1920, 1080, 1920, 1080 },
			    { 1920, 1200, 1920, 1080 },
			    { 2560, 1440, 1920, 1080 },
			    { 600, 1900, 600, 337 },
			};

			checks_t check;
			image_t  behind;

			for( const case_t& one : cases ) {
				check( read_behind( plain_picture( one.m_width, one.m_height, 40 ), behind ) );
				check( behind.m_width == one.m_expected_width && behind.m_height == one.m_expected_height );
			}

			// too many pixels, none that show, and no picture.
			check( !read_behind( plain_picture( max_picture_side + 1, 9, 40 ), behind ) );
			check( !read_behind( plain_picture( 1, 1, 40 ), behind ) );
			check( !read_behind( "not a picture", behind ) && !read_behind( "", behind ) );

			return check.m_passed;
		}

		// how much of a screen's width the edge between a dark and a lighter half takes.
		float edge_share( std::int32_t width ) {
			const std::int32_t height = width * 9 / 16;

			image_t picture;
			picture.m_width  = width;
			picture.m_height = height;

			for( std::int32_t index = 0; index < width * height; ++index )
				picture.m_pixels.insert( picture.m_pixels.end( ), 4, index % width < width / 2 ? 20 : 100 );

			const image_t behind = picture_behind( picture );
			std::int32_t  mixed{ };

			for( std::int32_t x = 0; x < width; ++x ) {
				const std::uint8_t value = behind.m_pixels[ static_cast< std::size_t >( x ) * 4 ];
				mixed += value != 20 && value != 100;
			}

			return static_cast< float >( mixed ) / static_cast< float >( width );
		}

		// the smaller the picture, the softer. a large one stays sharp.
		bool test_behind_softness( ) {
			return edge_share( 320 ) > edge_share( 640 ) && edge_share( 640 ) > edge_share( 1280 ) && edge_share( 1280 ) > 0.0f &&
			       edge_share( sharp_width ) == 0.0f && edge_share( behind_width ) == 0.0f;
		}

		// -- behind the page --

		// every picture is the same file. an address says which copies of it come: none of a "broken" one, no large one of a
		// "small" one.
		struct picture_server_t {
			std::string     m_file = plain_picture( 64, 36, 200 );
			std::atomic_int m_sent{ };  // the pictures asked for

			os::http_response_t send_picture( const os::http_request_t& request ) {
				++m_sent;

				const bool          large = std::strstr( request.m_url, "imw=1920" ) != nullptr;
				os::http_response_t response;

				if( std::strstr( request.m_url, "broken" ) || ( large && std::strstr( request.m_url, "small" ) ) )
					return response;

				request.m_sink( request.m_sink_context, m_file.data( ), m_file.size( ) );
				response.m_status = os::http_status_t::ok;

				return response;
			}

			// waits until so many were asked for.
			bool sends( int count ) const {
				waits_until( [ & ] { return m_sent >= count; } );
				return m_sent == count;
			}
		};

		// the page over maps whose pictures come from there.
		struct page_rig_t : workshop_page_rig_t {
			picture_server_t m_server;

			// the page's worker asks the server until then.
			~page_rig_t( ) {
				m_screen.remove( );
			}

			void add( std::uint64_t item, const std::string& address ) {
				g_steam.m_items.push_back( make_item( item ) );
				g_steam.m_pictures[ item ] = address;
			}

			bool start( ) {
				if( !workshop_page_rig_t::start( ) )
					return false;

				m_screen.set_picture_transport( member_callback< &picture_server_t::send_picture >, &m_server );
				return open( );
			}

			// the maps on this PC, which the page reads too, come before Steam's: a list that changes puts the pictures off.
			bool open( ) {
				return m_screen.open( ) && read_folders( ) && answer_items( g_steam.m_items.size( ) );
			}

			std::string shown( ) const {
				return m_page.backdrop( ).shown( );
			}

			// frames until something else shows behind the page.
			bool changes_from( const std::string& before ) {
				return frames_until( [ & ] { return shown( ) != before; } );
			}

			// frames until the row has its picture.
			bool pictured( std::int32_t row ) {
				return frames_until( [ & ] { return m_page.row( row ).m_pictured; } );
			}
		};

		// the marked map's picture, once it is there; the game's for a map that will never have one, and an empty list.
		bool test_page_backdrop( ) {
			page_rig_t rig;
			rig.add( 1, std::string{ server_address } + "1/" );
			rig.add( 2, std::string{ server_address } + "2/" );
			rig.add( 3, "" );
			rig.add( 4, "https://example.com/4.jpg" );
			rig.add( 5, std::string{ server_address } + "broken/" );
			rig.add( 6, std::string{ server_address } + "small/" );

			checks_t          check;
			const std::size_t before = ui_image_count( );

			// the game's shows until the first one is there.
			check( rig.start( ) && rig.shown( ) == game_picture( ) );
			rig.frame( WorkshopScreen::rest_seconds );
			check( rig.changes_from( game_picture( ) ) && run_time_source( rig.shown( ).c_str( ) ) );

			// one without an address, one from another server, and two whose large copy couldn't be fetched.
			const std::string first = rig.shown( );

			for( const std::int32_t row : { 2, 3, 4, 5 } ) {
				rig.m_screen.mark( 0 );
				rig.frame( 1.0f );
				check( rig.shown( ) == first );
				rig.m_screen.mark( row );
				check( rig.changes_from( first ) && rig.shown( ) == game_picture( ) );
			}

			// the last one's row has its picture all the same.
			check( rig.pictured( 5 ) && !rig.m_page.row( 4 ).m_pictured );

			// the search leaves nothing.
			rig.m_screen.mark( 0 );
			rig.frame( 1.0f );
			rig.m_screen.search( "nothing like it" );
			rig.frame( 1.0f );
			check( rig.shown( ) == game_picture( ) );

			// closed, it lets go of every picture once it has faded out.
			rig.m_screen.close( );
			check( rig.shown( ) == game_picture( ) && ui_image_count( ) > before );
			rig.frame( 1.0f );
			check( rig.shown( ).empty( ) && ui_image_count( ) == before );

			return check.m_passed;
		}

		// a page that opens asks for its pictures in its first frame, the second time too. another map's large one waits
		// until the mark rests.
		bool test_page_pictures_at_once( ) {
			page_rig_t rig;
			rig.add( 1, std::string{ server_address } + "1/" );
			rig.add( 2, std::string{ server_address } + "2/" );

			// a small one for each row, and the marked map's large one.
			checks_t check;
			check( rig.start( ) );
			rig.frame( );
			check( rig.m_server.sends( 3 ) && rig.pictured( 0 ) && rig.pictured( 1 ) );

			rig.m_screen.mark( 1 );
			rig.frame( );
			std::this_thread::sleep_for( std::chrono::milliseconds( 20 ) );
			check( rig.m_server.m_sent == 3 );
			rig.frame( WorkshopScreen::rest_seconds );
			check( rig.m_server.sends( 4 ) );

			// closed, they are all gone.
			rig.m_screen.close( );
			rig.frame( 1.0f );
			check( rig.open( ) );
			rig.frame( );

			return check.m_passed && rig.m_server.sends( 7 );
		}

		// waits for both copies of a marked map's picture.
		void fetch_picture( Pictures& pictures, std::uint64_t id, const std::string& address ) {
			pictures.request( { { id, address, true } } );

			for( int tries = 0, copies = 0; tries < 5000 && copies < 2; ++tries ) {
				if( pictures.tick( ) )
					++copies;
				else
					std::this_thread::sleep_for( std::chrono::milliseconds( 1 ) );
			}
		}

		void fetch_picture( Pictures& pictures, std::uint64_t id ) {
			fetch_picture( pictures, id, server_address + std::to_string( id ) + "/" );
		}

		// only the marked map's background stays, and the one that shows, however many come after it. the rows keep theirs.
		bool test_picture_kept( ) {
			picture_server_t server;
			ChamberBackdrop  backdrop;
			Pictures         pictures;
			pictures.set_transport( member_callback< &picture_server_t::send_picture >, &server );
			pictures.set_backdrop( &backdrop );

			fetch_picture( pictures, 1 );
			backdrop.show( pictures.behind( 1 ) );
			fetch_picture( pictures, 2 );
			fetch_picture( pictures, 3 );

			checks_t check;
			check( pictures.behind( 1 )[ 0 ] && !pictures.behind( 2 )[ 0 ] && pictures.behind( 3 )[ 0 ] );
			check( pictures.for_row( 1 )[ 0 ] && pictures.for_card( 2 )[ 0 ] );

			// past the capacity the oldest row goes.
			for( std::uint64_t id = 4; id < 4 + Pictures::capacity; ++id )
				fetch_picture( pictures, id );

			check( pictures.behind( 1 )[ 0 ] && !pictures.for_row( 1 )[ 0 ] );
			check( pictures.for_row( 3 + Pictures::capacity )[ 0 ] && pictures.behind( 3 + Pictures::capacity )[ 0 ] );

			return check.m_passed;
		}

		// a small picture that an older version saved beside a map gives way to the large one when the map is marked. one
		// that couldn't be fetched or isn't a picture leaves it, and a map without one gets none.
		bool test_saved_replaced( ) {
			TempFolder        folder{ "replaced_pictures" };
			const std::string own   = folder.file( "data/workshop" );
			const std::string saved = plain_picture( 32, 18, 20 );

			const auto file = [ &own ]( const char* name ) { return own + "/maps/workshop/" + name; };
			for( const char* name : { "1/thumb5.jpg", "2/thumb6.jpg", "3/thumb7.jpg" } )
				put_file( file( name ), saved );

			put_file( file( "4/map.bsp" ), "a map" );

			picture_server_t server;
			Pictures         pictures;
			pictures.set_transport( member_callback< &picture_server_t::send_picture >, &server );
			pictures.set_own_folder( own );

			checks_t check;
			fetch_picture( pictures, 1 );
			fetch_picture( pictures, 2, std::string{ server_address } + "small/" );
			fetch_picture( pictures, 4 );
			check( read_text( file( "1/thumb5.jpg" ) ) == server.m_file && read_text( file( "2/thumb6.jpg" ) ) == saved );
			check( find_picture( own, 4 ).empty( ) );

			server.m_file = "not a picture";
			fetch_picture( pictures, 3 );
			check( read_text( file( "3/thumb7.jpg" ) ) == saved );

			// a row that isn't marked doesn't touch it.
			server.m_file = plain_picture( 64, 36, 90 );
			pictures.release( );
			pictures.request( { { 3, std::string{ server_address } + "3/" } } );

			for( int tries = 0; tries < 5000 && !pictures.tick( ); ++tries )
				std::this_thread::sleep_for( std::chrono::milliseconds( 1 ) );

			return check.m_passed && read_text( file( "3/thumb7.jpg" ) ) == saved;
		}

		// -- on the loading screen --

		// the picture beside the map: the game's folder first, then the client's own. what isn't a picture, or a larger
		// one than a load has time for, is left alone.
		bool test_saved_picture( ) {
			TempFolder        folder{ "saved_pictures" };
			const std::string game = folder.file( "portal2" );
			const std::string own  = folder.file( "data/workshop" );

			put_file( game + "/maps/workshop/1/thumb5.jpg", plain_picture( 32, 18, 10 ) );
			put_file( own + "/maps/workshop/1/thumb5.jpg", plain_picture( 32, 18, 20 ) );
			put_file( own + "/maps/workshop/2/thumb6.jpg", plain_picture( 32, 18, 20 ) );
			put_file( own + "/maps/workshop/3/thumb7.jpg", "not a picture" );
			put_file( own + "/maps/workshop/4/thumb8.jpg", plain_picture( max_picture_side + 1, 1, 20 ) );
			put_file( own + "/maps/workshop/5/thumb9.jpg", std::string( max_picture_size + 1, 'x' ) );
			put_file( own + "/maps/workshop/6/other.jpg", plain_picture( 32, 18, 20 ) );

			checks_t check;
			image_t  behind;

			check( read_picture_behind( game, own, "workshop/1/map", behind ) && behind.m_pixels[ 0 ] == 10 );
			check( read_picture_behind( game, own, "maps/workshop/2/map.bsp", behind ) && behind.m_pixels[ 0 ] == 20 );

			for( const char* map : { "workshop/3/map", "workshop/4/map", "workshop/5/map", "workshop/6/map", "workshop/7/map",
			                         "sp_a1_intro1", "" } )
				check( !read_picture_behind( game, own, map, behind ) );

			return check.m_passed && !read_picture_behind( game, own, nullptr, behind );
		}

		// how the loading screen draws the picture in front.
		std::string picture_in_front( ) {
			const bool first = shown( loading::LoadingScreen::model_name, "backdrop_front" ) == "0";
			return shown( loading::LoadingScreen::model_name, first ? "backdrop_a" : "backdrop_b" );
		}

		// a workshop map shows its own picture. a restart reads nothing, and another map frees it.
		bool test_loading_picture( ) {
			TestClient        client;
			const FakeDisplay display{ client.client( ) };
			const TempFolder  folder{ "loading_picture" };
			client.set_user_data( folder.path( ) );

			const std::string picture = folder.file( "workshop/maps/workshop/8/thumb1.jpg" );
			put_file( picture, plain_picture( 32, 18, 20 ) );

			auto& screen = client.get< loading::LoadingScreen >( );
			if( !client.start< LoadHooks, loading::LoadingScreen >( ) )
				return false;

			checks_t          check;
			const std::size_t before = ui_image_count( );

			// the game's own, for a map without one.
			screen.begin( "workshop/9/map", true );
			const std::string plain = picture_in_front( );

			// a chamber's comes with the client.
			char chamber[ 48 ];
			check( chamber_picture( "sp_a1_intro3", chamber, sizeof( chamber ) ) );
			screen.begin( "sp_a1_intro3", true );
			check( picture_in_front( ).find( chamber ) != std::string::npos && ui_image_count( ) == before );

			// the workshop map's is made from its file, of which a restart needs nothing.
			screen.begin( "workshop/8/sp_a1_intro3", true );
			const std::string made = picture_in_front( );
			check( made.find( "workshop-" ) != std::string::npos && ui_image_count( ) == before + 1 );

			std::filesystem::remove( std::filesystem::u8path( picture ) );
			screen.begin( "workshop/8/sp_a1_intro3", true );
			check( picture_in_front( ) == made && ui_image_count( ) == before + 1 );

			// one without a picture.
			screen.begin( "workshop/9/map", true );
			check( picture_in_front( ) == plain && ui_image_count( ) == before );

			// removed, nothing is left.
			put_file( picture, plain_picture( 32, 18, 20 ) );
			screen.begin( "workshop/8/sp_a1_intro3", true );
			check( ui_image_count( ) == before + 1 );
			client.stop( );
			check( ui_image_count( ) == before );

			return check.m_passed;
		}

		constexpr test_t tests[]{
		    { "workshop picture behind", test_picture_behind },
		    { "workshop picture behind size", test_behind_size },
		    { "workshop picture behind softness", test_behind_softness },
		    { "workshop page backdrop", test_page_backdrop },
		    { "workshop page pictures at once", test_page_pictures_at_once },
		    { "workshop picture kept", test_picture_kept },
		    { "workshop saved picture replaced", test_saved_replaced },
		    { "workshop saved picture", test_saved_picture },
		    { "workshop loading picture", test_loading_picture },
		};
	}

	const add_tests_t add{ tests };
}

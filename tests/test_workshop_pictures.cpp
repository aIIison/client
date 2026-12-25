#include "tests.h"

#include "callback.h"
#include "events.h"
#include "game_state.h"
#include "http.h"
#include "loading/loading_screen.h"
#include "render/ui_image.h"
#include "render/ui_images.h"
#include "test_support.h"
#include "text.h"
#include "ui.h"
#include "workshop/map_files.h"
#include "workshop/map_picture.h"
#include "workshop/workshop_pictures.h"
#include "workshop/workshop_screen.h"

#include <chrono>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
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

		// small and opaque. what is light is dimmed, so text over an all white picture still reads.
		bool test_picture_behind( ) {
			checks_t check;

			for( const auto& [ grey, expected ] : { std::pair{ 40, 40 }, std::pair{ 128, 128 }, std::pair{ 255, 170 } } ) {
				const std::string file = plain_picture( 640, 400, static_cast< std::uint8_t >( grey ) );

				picture_sizes_t sizes;
				check( read_picture( file, sizes ) == false );  // a side over the page's limit

				image_t picture;
				check( decode_picture( reinterpret_cast< const std::uint8_t* >( file.data( ) ), file.size( ), 640, picture ) );

				const image_t behind = picture_behind( picture );
				check( behind.m_width == behind_width && behind.m_height == behind_height );
				check( behind.m_pixels[ 0 ] == expected && behind.m_pixels[ 2 ] == expected && behind.m_pixels[ 3 ] == 255 );
			}

			return check.m_passed;
		}

		// -- behind the page --

		// the page over made-up maps, whose pictures come from here.
		struct page_rig_t {
			Ui                   m_ui;
			Events               m_events;
			game_state_t         m_state{ };
			WorkshopScreen       m_screen;
			std::vector< map_t > m_maps;
			std::string          m_file = plain_picture( 64, 36, 200 );

			// the address of a map says whether its picture comes.
			void add( std::uint64_t id, const std::string& address ) {
				map_t map;
				map.m_id      = id;
				map.m_name    = "Map " + std::to_string( id );
				map.m_picture = address;
				m_maps.push_back( std::move( map ) );
			}

			bool start( ) {
				page_sources_t sources{ };
				sources.m_ui       = &m_ui;
				sources.m_events   = &m_events;
				sources.m_ask      = member_callback< &page_rig_t::ask >;
				sources.m_download = member_callback< &page_rig_t::download >;
				sources.m_context  = this;
				m_screen.set_picture_transport( member_callback< &page_rig_t::send_picture >, this );

				return m_screen.install( sources ) && m_screen.open( );
			}

			bool ask( const request_t& request ) {
				answer_t answer;
				answer.m_number = request.m_number;
				answer.m_maps   = m_maps;
				m_screen.show_answer( std::move( answer ) );

				return true;
			}

			bool download( const map_t& ) {
				return false;
			}

			os::http_response_t send_picture( const os::http_request_t& request ) {
				os::http_response_t response;
				if( std::strstr( request.m_url, "broken" ) )
					return response;

				request.m_sink( request.m_sink_context, m_file.data( ), m_file.size( ) );
				response.m_status = os::http_status_t::ok;

				return response;
			}

			void frame( float seconds = 0.01f ) {
				m_events.dispatch( frame_event_t{ 0, seconds, &m_state } );
			}

			std::string shown( ) const {
				return m_screen.backdrop( ).shown( );
			}

			// frames until something else shows behind the page, or not for a while.
			bool changes_from( const std::string& before ) {
				const auto deadline = std::chrono::steady_clock::now( ) + std::chrono::seconds( 10 );

				while( shown( ) == before && std::chrono::steady_clock::now( ) < deadline ) {
					frame( );
					std::this_thread::sleep_for( std::chrono::milliseconds( 1 ) );
				}

				return shown( ) != before;
			}
		};

		// the marked map's picture, once it is there; a chamber's for a map that will never have one, and an empty list.
		bool test_page_backdrop( ) {
			page_rig_t rig;
			rig.add( 1, std::string{ server_address } + "1/" );
			rig.add( 2, std::string{ server_address } + "2/" );
			rig.add( 3, "" );
			rig.add( 4, "https://example.com/4.jpg" );
			rig.add( 5, std::string{ server_address } + "broken/" );

			checks_t          check;
			const std::size_t before = ui_image_count( );

			// nothing shows until the first one is there.
			check( rig.start( ) && rig.shown( ).empty( ) );
			rig.frame( WorkshopScreen::rest_seconds );
			check( rig.changes_from( "" ) && run_time_source( rig.shown( ).c_str( ) ) );

			// one without an address, one from another server, and one that couldn't be fetched.
			const std::string first = rig.shown( );

			for( const std::int32_t row : { 2, 3, 4 } ) {
				rig.m_screen.mark( 0 );
				rig.frame( 1.0f );
				check( rig.shown( ) == first );
				rig.m_screen.mark( row );
				check( rig.changes_from( first ) && rig.shown( ) == plain_chamber );
			}

			// the search leaves nothing.
			rig.m_screen.mark( 0 );
			rig.frame( 1.0f );
			rig.m_screen.search( "nothing like it" );
			rig.frame( 1.0f );
			check( rig.shown( ) == plain_chamber );

			// closed, it lets go of every picture once it has faded out.
			rig.m_screen.close( );
			check( rig.shown( ) == plain_chamber && ui_image_count( ) > before );
			rig.frame( 1.0f );
			check( rig.shown( ).empty( ) && ui_image_count( ) == before );

			return check.m_passed;
		}

		void fetch_picture( Pictures& pictures, std::uint64_t id ) {
			pictures.request( { { id, std::string{ server_address } + std::to_string( id ) + "/" } } );

			for( int tries = 0; tries < 5000 && !pictures.tick( ); ++tries )
				std::this_thread::sleep_for( std::chrono::milliseconds( 1 ) );
		}

		// the picture behind the page stays however many others come after it.
		bool test_picture_kept( ) {
			page_rig_t      server;
			ChamberBackdrop backdrop;
			Pictures        pictures;
			pictures.set_transport( member_callback< &page_rig_t::send_picture >, &server );
			pictures.set_backdrop( &backdrop );

			fetch_picture( pictures, 1 );
			fetch_picture( pictures, 2 );
			backdrop.show( pictures.behind( 1 ) );

			for( std::uint64_t id = 3; id < 3 + Pictures::capacity; ++id )
				fetch_picture( pictures, id );

			return pictures.behind( 1 )[ 0 ] && !pictures.behind( 2 )[ 0 ] && pictures.behind( 3 + Pictures::capacity - 1 )[ 0 ];
		}

		// -- on the loading screen --

		void write_bytes( const std::string& path, const std::string& bytes ) {
			const auto file = std::filesystem::u8path( path );
			std::filesystem::create_directories( file.parent_path( ) );
			std::ofstream{ file, std::ios::binary } << bytes;
		}

		// the picture beside the map: the game's folder first, then the client's own. what isn't a picture, or a larger
		// one than a load has time for, is left alone.
		bool test_saved_picture( ) {
			TempFolder        folder{ "saved_pictures" };
			const std::string game = folder.file( "portal2" );
			const std::string own  = folder.file( "data/workshop" );

			write_bytes( game + "/maps/workshop/1/thumb5.jpg", plain_picture( 32, 18, 10 ) );
			write_bytes( own + "/maps/workshop/1/thumb5.jpg", plain_picture( 32, 18, 20 ) );
			write_bytes( own + "/maps/workshop/2/thumb6.jpg", plain_picture( 32, 18, 20 ) );
			write_bytes( own + "/maps/workshop/3/thumb7.jpg", "not a picture" );
			write_bytes( own + "/maps/workshop/4/thumb8.jpg", plain_picture( max_saved_side + 1, 1, 20 ) );
			write_bytes( own + "/maps/workshop/5/thumb9.jpg", std::string( max_saved_size + 1, 'x' ) );
			write_bytes( own + "/maps/workshop/6/other.jpg", plain_picture( 32, 18, 20 ) );

			checks_t check;
			image_t  behind;

			check( read_picture_behind( game, own, "workshop/1/map", behind ) && behind.m_pixels[ 0 ] == 10 );
			check( read_picture_behind( game, own, "maps/workshop/2/map.bsp", behind ) && behind.m_pixels[ 0 ] == 20 );

			for( const char* map : { "workshop/3/map", "workshop/4/map", "workshop/5/map", "workshop/6/map", "workshop/7/map",
			                         "sp_a1_intro1", "" } )
				check( !read_picture_behind( game, own, map, behind ) );

			return check.m_passed && !read_picture_behind( game, own, nullptr, behind );
		}

		// the loads' picture, and how often it was read.
		struct load_rig_t {
			int m_reads{ };

			bool picture( const char* level, image_t& behind ) {
				++m_reads;
				behind = { 1, 1, { 1, 2, 3, 255 } };

				return map_number( level ) != 9;
			}
		};

		// a workshop map shows its own picture. a restart reads nothing, and another map frees it.
		bool test_loading_picture( ) {
			Ui                     ui;
			Events                 events;
			load_rig_t             rig;
			loading::LoadingScreen screen;

			loading::LoadingScreen::sources_t sources{ };
			sources.m_ui      = &ui;
			sources.m_events  = &events;
			sources.m_picture = member_callback< &load_rig_t::picture >;
			sources.m_context = &rig;

			if( !screen.install( sources ) )
				return false;

			checks_t          check;
			const std::size_t before = ui_image_count( );

			// a chamber has one of its own.
			screen.begin( "sp_a1_intro3", true );
			check( text_is( screen.backdrop( ).shown( ), "sp_a1_intro3" ) && rig.m_reads == 0 );

			screen.begin( "workshop/8/sp_a1_intro3", true );
			const std::string shown = screen.backdrop( ).shown( );
			check( run_time_source( shown.c_str( ) ) && ui_image_count( ) == before + 1 );
			screen.begin( "workshop/8/sp_a1_intro3", true );
			check( shown == screen.backdrop( ).shown( ) && rig.m_reads == 1 );

			// one without a picture.
			screen.begin( "workshop/9/map", true );
			check( text_is( screen.backdrop( ).shown( ), plain_chamber ) && ui_image_count( ) == before && rig.m_reads == 2 );

			// removed, nothing is left.
			screen.begin( "workshop/8/sp_a1_intro3", true );
			screen.remove( );
			check( ui_image_count( ) == before );

			return check.m_passed;
		}

		constexpr test_t tests[]{
		    { "workshop picture behind", test_picture_behind },
		    { "workshop page backdrop", test_page_backdrop },
		    { "workshop picture kept", test_picture_kept },
		    { "workshop saved picture", test_saved_picture },
		    { "workshop loading picture", test_loading_picture },
		};
	}

	test_table_t workshop_pictures_tests( ) noexcept {
		return make_table( tests );
	}
}

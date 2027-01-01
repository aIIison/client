#include "tests.h"

#include "callback.h"
#include "events.h"
#include "game_state.h"
#include "http.h"
#include "render/ui_image.h"
#include "screen_input.h"
#include "test_support.h"
#include "text.h"
#include "ui.h"
#include "workshop/local_maps.h"
#include "workshop/map_files.h"
#include "workshop/map_index.h"
#include "workshop/workshop_maps.h"
#include "workshop/workshop_pictures.h"
#include "workshop/workshop_screen.h"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>
#include <thread>
#include <utility>
#include <vector>

// the Workshop page: the lists, the pictures and what the player presses, all without Steam.
namespace p2sr::tests {
	namespace {
		using namespace workshop;

		// -- the maps --

		map_t make_map( std::uint64_t id, const char* name, const char* author, const char* file = "" ) {
			map_t map;
			map.m_id     = id;
			map.m_item   = id;
			map.m_name   = name;
			map.m_author = author;
			map.m_file   = file;

			return map;
		}

		// a second page adds only what is new, and the search reads names, authors and numbers.
		bool test_lists( ) {
			std::vector< map_t > maps;
			add_maps( maps, { make_map( 11, "Relay", "Chell" ), make_map( 12, "", "" ) } );
			add_maps( maps, { make_map( 12, "Again", "Chell" ), make_map( 13, "Vault", "Relayer" ) } );

			const bool added = maps.size( ) == 3 && maps[ 1 ].m_name == "Unnamed map" &&
			                   maps[ 1 ].m_author.empty( ) && maps[ 2 ].m_id == 13;

			std::vector< std::size_t > found;
			find_maps( maps, "relay", players_t::any, found );
			const bool texts = found == std::vector< std::size_t >{ 0, 2 };

			find_maps( maps, "12", players_t::any, found );
			const bool number = found == std::vector< std::size_t >{ 1 };

			find_maps( maps, "", players_t::any, found );

			return added && texts && number && found.size( ) == 3;
		}

		bool test_percent( ) {
			download_t download;
			download.m_received = 34;
			const bool unknown  = download_percent( download ) == 0;

			download.m_total = 100;
			const bool part  = download_percent( download ) == 34;

			download.m_received = 200;

			return unknown && part && download_percent( download ) == 100;
		}

		// -- the pictures --

		// only Steam's own picture servers, over HTTPS, and a copy of the size asked for.
		bool test_picture_addresses( ) {
			checks_t check;

			check( small_picture( "https://images.steamusercontent.com/ugc/1/A/?imw=5000" ) ==
			       "https://images.steamusercontent.com/ugc/1/A/"
			       "?imw=512&imh=512&ima=fit&impolicy=Letterbox&letterbox=false" );
			check( large_picture( "https://images.steamusercontent.com/ugc/1/A/?imw=512" ) ==
			       "https://images.steamusercontent.com/ugc/1/A/"
			       "?imw=1920&imh=1920&ima=fit&impolicy=Letterbox&letterbox=false" );
			check( !small_picture( "https://steamuserimages-a.akamaihd.net/ugc/1/A/" ).empty( ) );

			// not HTTPS, another server, and ones that only look like Steam's.
			check( small_picture( "http://images.steamusercontent.com/ugc/1/A/" ).empty( ) );
			check( small_picture( "https://example.com/a.jpg" ).empty( ) && large_picture( "https://example.com/a.jpg" ).empty( ) );
			check( small_picture( "https://images.steamusercontent.com.example.com/a.jpg" ).empty( ) );
			check( small_picture( "https://images.steamusercontent.com@example.com/a.jpg" ).empty( ) );
			check( small_picture( "" ).empty( ) );

			return check.m_passed;
		}

		bool decodes( const std::string& file, std::int32_t max_side, image_t& picture ) {
			return decode_picture( reinterpret_cast< const std::uint8_t* >( file.data( ) ), file.size( ), max_side, picture );
		}

		// a PNG file whose left half is white and whose right half is black.
		std::string two_halves( std::int32_t width, std::int32_t height ) {
			std::vector< std::uint8_t > pixels;

			for( std::int32_t index = 0; index < width * height; ++index )
				pixels.insert( pixels.end( ), 4, index % width < width / 2 ? 255 : 0 );

			return encode_png( pixels.data( ), width, height, static_cast< std::size_t >( width ) * 4 );
		}

		// Steam's small pictures are progressive JPEGs. a side over the limit is refused.
		bool test_picture_decoding( ) {
			const std::string progressive = read_text( fixture_path( "fixtures/ui/progressive.jpg" ) );
			image_t           picture;

			const bool read = decodes( progressive, 512, picture ) && picture.m_width > 1 &&
			                  picture.m_pixels.size( ) ==
			                      static_cast< std::size_t >( picture.m_width ) * static_cast< std::size_t >( picture.m_height ) * 4;

			const std::int32_t side  = picture.m_width;
			const bool         large = !decodes( progressive, side - 1, picture ) && picture.m_pixels.empty( );

			// one whose last blocks stand right before the end of a scan.
			const bool whole = decodes( read_text( fixture_path( "fixtures/ui/progressive_end.jpg" ) ), 512, picture ) &&
			                   picture.m_width == 64 && picture.m_height == 36;

			const bool broken = !decodes( "not a picture", 512, picture ) && !decodes( "", 512, picture );

			return read && large && whole && broken;
		}

		// shrinking takes the mean, and what sticks out at the sides is cut.
		bool test_picture_scaling( ) {
			image_t picture;
			if( !decodes( two_halves( 6, 2 ), 512, picture ) )
				return false;

			// two of six columns are cut at either side: one white and one black stay.
			const image_t cut  = scaled_to_fill( picture, 2, 2 );
			const bool    ends = cut.m_width == 2 && cut.m_height == 2 && cut.m_pixels.size( ) == 16 &&
			                  cut.m_pixels[ 0 ] == 255 && cut.m_pixels[ 3 ] == 255 && cut.m_pixels[ 4 ] == 0;

			// one pixel is half white and half black.
			const image_t one  = scaled_to_fill( picture, 1, 1 );
			const bool    mean = one.m_pixels.size( ) == 4 && one.m_pixels[ 0 ] == 128;

			// at its own height only the sides go: two white and two black columns stay.
			const image_t same = scaled_to_fill( picture, 4, 2 );
			const bool    kept = same.m_pixels.size( ) == 32 && same.m_pixels[ 4 ] == 255 && same.m_pixels[ 8 ] == 0 &&
			                  same.m_pixels[ 20 ] == 255 && same.m_pixels[ 24 ] == 0;

			const image_t larger = scaled_to_fill( picture, 60, 20 );

			return ends && mean && kept && larger.m_pixels.size( ) == 60 * 20 * 4 && larger.m_pixels[ 0 ] == 255 &&
			       scaled_to_fill( { }, 2, 2 ).m_pixels.empty( );
		}

		// a picture server that answers every address but those with "missing" in them.
		struct server_t {
			std::atomic_int m_requests{ };
			std::string     m_file = two_halves( 64, 36 );

			os::http_response_t answer( const os::http_request_t& request ) {
				++m_requests;

				os::http_response_t response;
				if( std::string( request.m_url ).find( "missing" ) != std::string::npos )
					return response;

				request.m_sink( request.m_sink_context, m_file.data( ), m_file.size( ) );
				response.m_status = os::http_status_t::ok;

				return response;
			}
		};

		// as many pictures as came in before the deadline.
		int wait_for_pictures( Pictures& pictures, int count ) {
			const auto deadline = std::chrono::steady_clock::now( ) + std::chrono::seconds( 10 );
			int        ready{ };

			while( ready < count && std::chrono::steady_clock::now( ) < deadline ) {
				if( pictures.tick( ) )
					++ready;
				else
					std::this_thread::sleep_for( std::chrono::milliseconds( 1 ) );
			}

			return ready;
		}

		// each is fetched once, a missing one stays away, and closing the page frees them.
		bool test_picture_loading( ) {
			const std::string server_address = "https://images.steamusercontent.com/ugc/";
			server_t          server;
			Pictures          pictures;
			pictures.set_transport( member_callback< &server_t::answer >, &server );

			const std::vector< Pictures::wanted_t > wanted{
			    { 1, server_address + "1/" },
			    { 2, server_address + "missing/" },
			    { 3, "https://example.com/3.jpg" },
			};

			pictures.request( wanted );
			const bool came = wait_for_pictures( pictures, 2 ) == 2 && server.m_requests == 2;

			const bool shown = pictures.for_row( 1 )[ 0 ] && pictures.for_card( 1 )[ 0 ] && !pictures.for_row( 2 )[ 0 ] &&
			                   !pictures.for_row( 3 )[ 0 ];

			// asked again, nothing is fetched twice.
			pictures.request( wanted );
			const bool kept = !pictures.tick( ) && server.m_requests == 2;

			pictures.release( );
			const bool freed = !pictures.for_row( 1 )[ 0 ];

			// the next opening fetches it again.
			pictures.request( { wanted[ 0 ] } );

			return came && shown && kept && freed && wait_for_pictures( pictures, 1 ) == 1 && pictures.for_row( 1 )[ 0 ];
		}

		// -- the page --

		// the page over a made-up Steam, which writes down what it is asked.
		struct rig_t {
			Ui             m_ui;
			Events         m_events;
			game_state_t   m_state{ };
			WorkshopScreen m_screen;

			const char*   m_missing{ };
			bool          m_answers{ true };  // at once
			std::uint64_t m_here{ 1 };        // how many of the first maps are on this PC
			request_t     m_request{ };
			std::string   m_search;
			int           m_requests{ };
			download_t    m_download{ };
			std::string   m_log;
			std::string   m_details_log;  // the maps whose details were asked for
			server_t      m_server;
			LocalMaps*    m_local{ };  // the maps on this PC, in place of made-up ones
			bool          m_paused{ };

			// a hundred maps a page, two pages.
			static constexpr std::uint64_t page_size{ 100 };

			bool start( ) {
				page_sources_t sources{ };
				sources.m_missing       = member_callback< &rig_t::missing >;
				sources.m_ask           = member_callback< &rig_t::ask >;
				sources.m_read_download = member_callback< &rig_t::read_download >;
				sources.m_download      = member_callback< &rig_t::download >;
				sources.m_cancel        = member_callback< &rig_t::cancel >;
				sources.m_play          = member_callback< &rig_t::play >;
				sources.m_paused        = member_callback< &rig_t::paused >;
				sources.m_subscribe     = member_callback< &rig_t::subscribe >;
				sources.m_vote          = member_callback< &rig_t::vote >;
				sources.m_read_vote     = member_callback< &rig_t::read_vote >;
				sources.m_read_details  = member_callback< &rig_t::read_details >;
				sources.m_context       = this;

				m_screen.set_picture_transport( member_callback< &server_t::answer >, &m_server );
				m_screen.use( { &m_events, nullptr, nullptr, &m_ui } );
				return m_screen.install( sources );
			}

			bool paused( ) const {
				return m_paused;
			}

			const char* missing( ) {
				return m_missing;
			}

			bool ask( const request_t& request ) {
				m_request = request;
				m_search  = request.m_search;
				++m_requests;

				if( m_local && request.m_list == list_t::on_this_pc )
					return m_local->ask( request );

				if( m_answers )
					answer( request.m_number );

				return true;
			}

			// the first maps are on this PC.
			void answer( std::uint32_t number ) {
				answer_t answer;
				answer.m_number = number;
				answer.m_more   = m_request.m_page == 1 && !whole_list( m_request.m_list );

				const auto first = static_cast< std::uint64_t >( m_request.m_page - 1 ) * page_size + 1;

				for( std::uint64_t id = first; id < first + page_size; ++id ) {
					const std::string name = "Map " + std::to_string( id );
					const std::string file = "workshop/" + std::to_string( id ) + "/map";
					answer.m_maps.push_back( make_map( id, name.c_str( ), "Chell", id <= m_here ? file.c_str( ) : "" ) );
				}

				m_screen.show_answer( std::move( answer ) );
			}

			void read_download( download_t& download ) {
				download = m_download;
			}

			bool download( const map_t& map ) {
				m_log += "download:" + std::to_string( map.m_id ) + ";";

				m_download         = { };
				m_download.m_id    = map.m_id;
				m_download.m_state = download_t::state_t::running;
				m_download.m_total = 100;

				return true;
			}

			void cancel( ) {
				m_log += "cancel;";
				m_download.m_state = download_t::state_t::none;
			}

			bool play( const char* file ) {
				m_log += std::string( "play:" ) + file + ";";
				return true;
			}

			bool subscribe( std::uint64_t id, bool subscribe ) {
				m_log += ( subscribe ? "subscribe:" : "unsubscribe:" ) + std::to_string( id ) + ";";
				return true;
			}

			bool vote( std::uint64_t id, vote_t vote ) {
				m_log += ( vote == vote_t::up ? "up:" : "down:" ) + std::to_string( id ) + ";";
				return true;
			}

			void read_vote( std::uint64_t id ) {
				m_log += "read_vote:" + std::to_string( id ) + ";";
			}

			void read_details( std::uint64_t id ) {
				m_details_log += std::to_string( id ) + ";";
			}

			void frame( float seconds = 0.01f ) {
				m_events.dispatch( frame_event_t{ 0, seconds, &m_state } );
			}

			// what was asked for since the last call.
			std::string log( ) {
				return std::exchange( m_log, { } );
			}

			std::size_t listeners( ) const {
				return m_events.listener_count( event_t::frame );
			}
		};

		// frames reach it only while it is open, the keys move through rows and lists, and a running map closes it.
		bool test_page_keys( ) {
			rig_t rig;
			if( !rig.start( ) || rig.listeners( ) != 0 )
				return false;

			checks_t        check;
			WorkshopScreen& screen = rig.m_screen;

			check( screen.open( ) && rig.listeners( ) == 1 && screen.list( ) == list_t::subscribed );
			check( screen.map_count( ) == 100 && screen.marked( ) == 0 && text_is( screen.card( ).m_name, "Map 1" ) );

			// the rows, stopping at both ends.
			screen.key( ui_key::up );
			check( screen.marked( ) == 0 );
			screen.key( ui_key::end );
			check( screen.marked( ) == 99 && text_is( screen.row( 99 ).m_name, "Map 100" ) );
			screen.key( ui_key::page_up );
			check( screen.marked( ) == 91 );
			screen.key( ui_key::home );
			screen.key( ui_key::down );
			check( screen.marked( ) == 1 );

			// the lists, round and round.
			screen.key( ui_key::left );
			check( screen.list( ) == list_t::newest );
			screen.key( ui_key::right );
			check( screen.list( ) == list_t::subscribed );

			// Escape closes it, and so does a map.
			screen.key( ui_key::escape );
			check( !screen.showing( ) );

			// opened again while it fades out, it goes on; else no frame reaches it after that.
			check( screen.open( ) && rig.listeners( ) == 1 );
			screen.close( );
			rig.frame( 1.0f );
			check( rig.listeners( ) == 0 );

			screen.open( );
			copy_text( rig.m_state.m_map, "sp_a1_intro1" );
			rig.frame( );
			check( !screen.showing( ) );

			// switched off, it stays closed.
			screen.set_enabled( false );
			check( !screen.open( ) );

			return check.m_passed;
		}

		// the page searches a whole list itself; Steam searches its own, once the player stops typing.
		bool test_page_search( ) {
			rig_t rig;
			if( !rig.start( ) || !rig.m_screen.open( ) )
				return false;

			checks_t        check;
			WorkshopScreen& screen = rig.m_screen;

			screen.search( "map 42" );
			check( screen.map_count( ) == 1 && rig.m_requests == 1 && text_is( screen.card( ).m_name, "Map 42" ) );

			screen.search( "nothing like it" );
			check( screen.map_count( ) == 0 && screen.marked( ) == -1 && screen.note( )[ 0 ] );

			// back among the others, nothing is asked again.
			screen.search( "" );
			check( screen.map_count( ) == 100 && rig.m_requests == 1 );

			screen.show_list( list_t::popular );
			check( rig.m_requests == 2 );
			screen.search( "re" );
			screen.search( "relay" );
			rig.frame( );
			check( rig.m_requests == 2 );
			rig.frame( WorkshopScreen::typing_seconds );
			check( rig.m_requests == 3 && rig.m_search == "relay" );

			return check.m_passed;
		}

		// an answer to an older request is dropped, and one that comes after closing too.
		bool test_page_answers( ) {
			rig_t rig;
			rig.m_answers = false;
			if( !rig.start( ) || !rig.m_screen.open( ) )
				return false;

			checks_t            check;
			WorkshopScreen&     screen = rig.m_screen;
			const std::uint32_t first  = rig.m_request.m_number;

			check( screen.map_count( ) == 0 && screen.note( )[ 0 ] );
			screen.show_list( list_t::newest );
			rig.answer( first );
			check( screen.map_count( ) == 0 );
			rig.answer( rig.m_request.m_number );
			check( screen.map_count( ) == 100 );

			// a list that can't be loaded says why.
			screen.show_list( list_t::popular );
			answer_t failed;
			failed.m_number  = rig.m_request.m_number;
			failed.m_problem = "Steam didn't answer.";
			screen.show_answer( std::move( failed ) );
			check( text_is( screen.note( ), "Steam didn't answer." ) );

			// Retry asks once more; there is nothing to try again after that.
			const int asked = rig.m_requests;
			screen.key( ui_key::r );
			screen.key( ui_key::r );
			check( rig.m_requests == asked + 1 );
			rig.answer( rig.m_request.m_number );
			check( screen.map_count( ) == 100 );

			screen.show_list( list_t::newest );
			screen.close( );
			rig.answer( rig.m_request.m_number );
			check( screen.map_count( ) == 0 );

			return check.m_passed;
		}

		// a map that isn't here is downloaded, and starts once it is there.
		bool test_page_download( ) {
			rig_t rig;
			if( !rig.start( ) || !rig.m_screen.open( ) )
				return false;

			checks_t        check;
			WorkshopScreen& screen = rig.m_screen;

			// the first one is here.
			screen.key( ui_key::enter );
			check( rig.log( ) == "play:workshop/1/map;" );
			screen.key( ui_key::d );
			check( rig.log( ).empty( ) );

			// the second one comes first.
			screen.key( ui_key::down );
			screen.key( ui_key::enter );
			check( rig.log( ) == "download:2;" && screen.progress( ).m_running );

			rig.m_download.m_received = 34;
			rig.frame( );
			check( text_is( screen.row( 1 ).m_state, "34%" ) && screen.progress( ).m_percent == 34 );

			rig.m_download.m_state = download_t::state_t::done;
			copy_text( rig.m_download.m_file, "workshop/2/map" );
			rig.frame( );
			check( rig.log( ) == "play:workshop/2/map;" && screen.card( ).m_here && !screen.progress( ).m_running );

			// the third one is cancelled with the key that started it, and never starts.
			screen.key( ui_key::down );
			screen.key( ui_key::enter );
			screen.key( ui_key::d );
			rig.frame( );
			check( rig.log( ) == "download:3;cancel;" && !screen.progress( ).m_running && !screen.card( ).m_here );

			// one at a time.
			screen.key( ui_key::d );
			screen.key( ui_key::down );
			screen.key( ui_key::enter );
			check( rig.log( ) == "download:3;" );

			return check.m_passed;
		}

		// a vote and a subscription are sent only when pressed, and show only once Steam did it.
		bool test_page_account( ) {
			rig_t rig;
			if( !rig.start( ) || !rig.m_screen.open( ) )
				return false;

			checks_t        check;
			WorkshopScreen& screen = rig.m_screen;

			// moving past maps asks for no vote; resting on one asks once.
			screen.key( ui_key::down );
			rig.frame( );
			screen.key( ui_key::down );
			rig.frame( WorkshopScreen::rest_seconds );
			rig.frame( WorkshopScreen::rest_seconds );
			check( rig.log( ) == "read_vote:3;" );

			screen.key( ui_key::s );
			check( rig.log( ) == "subscribe:3;" && !screen.card( ).m_subscribed );
			screen.set_subscribed( 3, true );
			check( screen.card( ).m_subscribed );
			screen.key( ui_key::s );
			check( rig.log( ) == "unsubscribe:3;" );

			screen.key( ui_key::t );
			check( rig.log( ) == "up:3;" && screen.card( ).m_vote == 0 );
			screen.set_vote( 3, vote_t::up );
			screen.key( ui_key::t );
			check( rig.log( ).empty( ) && screen.card( ).m_vote == 1 );
			screen.key( ui_key::t, true );
			check( rig.log( ) == "down:3;" );

			// another map's vote isn't this one's.
			screen.set_vote( 4, vote_t::down );
			check( screen.card( ).m_vote == 1 );

			return check.m_passed;
		}

		// without Steam: the maps on this PC, and why the rest is missing.
		bool test_page_offline( ) {
			rig_t rig;
			rig.m_missing = "Steam isn't connected.";
			if( !rig.start( ) || !rig.m_screen.open( ) )
				return false;

			checks_t        check;
			WorkshopScreen& screen = rig.m_screen;

			check( screen.list( ) == list_t::on_this_pc && screen.map_count( ) == 100 );
			screen.key( ui_key::enter );
			check( rig.log( ) == "play:workshop/1/map;" );

			// nothing goes to Steam.
			screen.key( ui_key::s );
			screen.key( ui_key::t );
			screen.key( ui_key::down );
			screen.key( ui_key::d );
			rig.frame( WorkshopScreen::rest_seconds );
			check( rig.log( ).empty( ) );

			screen.show_list( list_t::popular );
			check( screen.map_count( ) == 0 && rig.m_requests == 1 && text_is( screen.note( ), "Steam isn't connected." ) );

			// Steam is back at Retry.
			rig.m_missing = nullptr;
			screen.key( ui_key::r );
			check( screen.map_count( ) == 100 && rig.m_requests == 2 );

			return check.m_passed;
		}

		// back from a map the page has its list, search and marked map again, without asking for them.
		bool test_page_return( ) {
			rig_t rig;
			if( !rig.start( ) || !rig.m_screen.open( ) )
				return false;

			checks_t        check;
			WorkshopScreen& screen = rig.m_screen;

			screen.search( "map 1" );
			screen.key( ui_key::enter );
			check( screen.played( "Workshop/1/MAP" ) && !screen.played( "workshop/1/other" ) && !screen.played( "" ) );

			// the map runs, ends, and the menu is there for a frame.
			copy_text( rig.m_state.m_map, "workshop/1/map" );
			rig.frame( );
			rig.frame( 1.0f );
			check( !screen.showing( ) && screen.open_after_leaving( ) );
			rig.frame( );
			rig.log( );
			rig.m_details_log.clear( );
			rig.m_state.m_map[ 0 ] = '\0';
			rig.frame( );
			check( !screen.showing( ) );
			rig.frame( );
			check( screen.showing( ) && rig.m_requests == 1 && screen.map_count( ) == 12 && screen.marked( ) == 0 );
			check( rig.listeners( ) == 1 );

			// the marked map's card came with that frame, or comes with the next one: nobody scrolls.
			rig.frame( );
			check( rig.log( ) == "read_vote:1;" && rig.m_details_log == "1;" );

			return check.m_passed;
		}

		// over a paused map: it has its list again, stays while the pause does, and the map picked there counts as played
		// once it starts.
		bool test_page_over_map( ) {
			rig_t rig;
			rig.m_here = 2;
			if( !rig.start( ) || !rig.m_screen.open( ) )
				return false;

			checks_t        check;
			WorkshopScreen& screen = rig.m_screen;
			screen.key( ui_key::enter );

			// the map runs: the page at the menu closes, and doesn't open over it without a pause.
			copy_text( rig.m_state.m_map, "workshop/1/map" );
			rig.frame( );
			rig.frame( 1.0f );
			check( !screen.showing( ) && screen.open_over_map( players_t::any ) );
			rig.frame( );
			check( !screen.showing( ) );

			rig.m_paused = true;
			check( screen.open_over_map( players_t::any ) );
			rig.frame( );
			check( screen.showing( ) && rig.m_requests == 1 && screen.marked( ) == 0 );

			// the next one, which the check before a run may still call off.
			screen.mark( 1 );
			screen.key( ui_key::enter );
			check( screen.played( "workshop/1/map" ) );
			screen.went_on( "workshop/2/map" );
			check( screen.played( "workshop/2/map" ) );

			// the game goes on.
			rig.m_paused = false;
			rig.frame( );
			check( !screen.showing( ) );

			// a session for two: Steam is asked for such maps alone, and P doesn't change that.
			rig.m_paused = true;
			screen.show_list( list_t::popular );
			check( screen.open_over_map( players_t::two ) && rig.m_request.m_players == players_t::two );

			const int requests = rig.m_requests;
			screen.key( ui_key::p );
			check( rig.m_requests == requests );

			return check.m_passed;
		}

		// the map after the one played: here, not here, and at the end of what was loaded.
		bool test_page_next( ) {
			rig_t rig;
			rig.m_here = 2;
			if( !rig.start( ) || !rig.m_screen.open( ) )
				return false;

			checks_t        check;
			WorkshopScreen& screen = rig.m_screen;
			bool            more{ };

			check( !screen.next( more ) && !more );
			screen.key( ui_key::enter );

			const map_t* next = screen.next( more );
			check( next && next->m_file == "workshop/2/map" && !more );
			screen.went_on( "workshop/2/map" );
			check( screen.marked( ) == 1 && screen.played( "workshop/2/map" ) );

			next = screen.next( more );
			check( next && next->m_id == 3 && next->m_file.empty( ) );

			// the last one of the search, in a list that came whole.
			screen.search( "map 2" );
			screen.show_list( list_t::popular );
			screen.search( "" );
			check( rig.m_requests == 2 );
			screen.went_on( "workshop/100/map" );
			check( !screen.next( more ) );

			return check.m_passed;
		}

		// without a download source the page never opens, and asks nothing.
		bool test_no_download( ) {
			rig_t rig;
			if( !rig.start( ) )
				return false;

			page_sources_t sources{ };
			sources.m_ask     = member_callback< &rig_t::ask >;
			sources.m_context = &rig;

			WorkshopScreen& screen = rig.m_screen;
			screen.use( { &rig.m_events, nullptr, nullptr, &rig.m_ui } );
			return screen.available( ) && screen.install( sources ) && !screen.available( ) && !screen.open( ) &&
			       !screen.open_after_leaving( ) && !screen.showing( ) && rig.m_requests == 0;
		}

		// -- the files --

		// only a name that is one word of a console command may start.
		bool test_map_names( ) {
			checks_t check;

			check( plain_map_name( "workshop/1789036384593120/1737396944" ) && plain_map_name( "workshop/1/A_b-3" ) );

			for( const char* name : { "", "workshop/", "workshop/1", "workshop/1/", "workshop/x/map", "workshop/1/a b",
			                          "workshop/1/a;quit", "workshop/1/../map", "workshop/1/a\"", "sp_a1_intro1" } )
				check( !plain_map_name( name ) );

			const std::string longest = "workshop/1/" + std::string( max_map_name - 12, 'a' );
			check( plain_map_name( longest.c_str( ) ) && !plain_map_name( ( longest + "a" ).c_str( ) ) );

			return check.m_passed;
		}

		// a map with one entity.
		std::string make_bsp( const char* class_name ) {
			return map_text( std::string( "{\n\"classname\" \"" ) + class_name + "\"\n}\n" );
		}

		// a game folder and the client's own, with maps of every kind.
		struct local_rig_t {
			TempFolder m_folder{ "workshop_files" };
			rig_t      m_page;
			LocalMaps  m_maps;

			void add( const char* folder, const char* number, const char* file, const std::string& text ) {
				put_file( m_folder.file( folder ) + "/maps/workshop/" + number + "/" + file, text );
			}

			bool start( ) {
				add( "portal2", "11", "relay.bsp", make_bsp( "info_player_start" ) );
				add( "portal2", "11", "thumb77.jpg", "picture" );
				add( "portal2", "12", "both.bsp", make_bsp( "info_coop_spawn" ) );
				add( "portal2", "13", "two words.bsp", make_bsp( "info_player_start" ) );
				add( "portal2", "14", "broken.bsp", "not a map" );
				add( "portal2", "15", "thumb88.jpg", "picture" );
				add( "portal2", "other", "a.bsp", make_bsp( "info_player_start" ) );
				add( "data/workshop", "18000000000000000000", "1335760908.bsp", make_bsp( "info_player_start" ) );
				add( "data/workshop", "11", "relay.bsp", make_bsp( "info_player_start" ) );

				m_maps.connect( m_page.m_screen, m_folder.file( "portal2" ), m_folder.file( "data" ) );

				return m_page.start( );
			}

			// until the worker's list was taken.
			bool read( ) {
				const std::uint32_t before   = m_maps.revision( );
				const auto          deadline = std::chrono::steady_clock::now( ) + std::chrono::seconds( 10 );
				m_maps.refresh( );

				while( m_maps.revision( ) == before && std::chrono::steady_clock::now( ) < deadline ) {
					std::this_thread::sleep_for( std::chrono::milliseconds( 1 ) );
					m_maps.tick( );
				}

				return m_maps.revision( ) != before;
			}
		};

		// both folders, coop maps marked, with the file's name until Steam gives one; what isn't a map stays out.
		bool test_local_maps( ) {
			local_rig_t rig;
			if( !rig.start( ) || rig.m_maps.revision( ) != 0 )
				return false;

			// a file says for how many it is before the folders were read.
			checks_t check;
			check( rig.m_maps.coop( "workshop/12/both" ) && !rig.m_maps.coop( "workshop/11/relay" ) &&
			       !rig.m_maps.coop( "workshop/99/gone" ) && !rig.m_maps.coop( "sp_a1_intro2" ) );

			if( !rig.read( ) || rig.m_maps.maps( ).size( ) != 3 )
				return false;

			const auto& maps = rig.m_maps.maps( );

			check( maps[ 0 ].m_name == "both" && maps[ 0 ].m_coop && !maps[ 0 ].m_ours );
			check( rig.m_maps.coop( "workshop/12/both" ) && !rig.m_maps.coop( "workshop/11/relay" ) );
			check( maps[ 1 ].m_name == "Map 1335760908" && maps[ 1 ].m_ours && maps[ 1 ].m_number == 18000000000000000000u );
			check( maps[ 2 ].m_name == "relay" && !maps[ 2 ].m_ours && maps[ 2 ].m_item == 77 && maps[ 2 ].m_size > 0 );
			check( rig.m_maps.file( 11 ) == "workshop/11/relay" && rig.m_maps.file( 14 ).empty( ) );

			// only a file that is there may start.
			const std::string root = rig.m_folder.path( );
			check( map_is_here( root, { }, "workshop/11/relay" ) && !map_is_here( root, { }, "workshop/11/other" ) &&
			       !map_is_here( root, { }, "workshop/13/two words" ) );

			return check.m_passed;
		}

		std::int64_t last_played( void*, const std::string& file ) {
			return file == "workshop/11/relay" ? 100 : 0;
		}

		// the map played last is the first one.
		bool test_local_order( ) {
			local_rig_t rig;
			if( !rig.start( ) )
				return false;

			rig.m_maps.set_last_played( &last_played, nullptr );

			return rig.read( ) && rig.m_maps.maps( )[ 0 ].m_name == "relay" && rig.m_maps.maps( )[ 1 ].m_name == "both";
		}

		// Steam's names reach the page and are there again without Steam.
		bool test_local_names( ) {
			local_rig_t rig;
			if( !rig.start( ) || !rig.read( ) )
				return false;

			checks_t check;
			check( rig.m_maps.take_unnamed( 50 ) == std::vector< std::uint64_t >{ 77 } && rig.m_maps.take_unnamed( 50 ).empty( ) );
			rig.m_maps.give_back( { 77 } );
			check( rig.m_maps.take_unnamed( 50 ).size( ) == 1 );

			// a newer version of the item: the older file has its name too.
			map_t told       = make_map( 999, "Laser\nRelay", "" );
			told.m_item      = 77;
			told.m_author_id = 5;
			rig.m_maps.learn( told );
			rig.m_maps.learn_author( 5, "Chell" );
			rig.m_maps.stop( );
			rig.m_maps.remove( );

			// the next start reads them, and leaves the coop flag as it was read.
			rig.m_maps.connect( rig.m_page.m_screen, rig.m_folder.file( "portal2" ), rig.m_folder.file( "data" ) );
			check( rig.m_maps.name_of( "workshop/11/relay" ) == "Laser Relay" );
			check( rig.m_maps.name_of( "maps/workshop/11/relay.bsp" ) == "Laser Relay" );
			check( rig.m_maps.name_of( "workshop/12/both" ).empty( ) && rig.m_maps.name_of( "sp_a1_intro2" ).empty( ) );

			// what it was told before it stopped announces no list now.
			rig.m_maps.tick( );
			check( rig.m_maps.revision( ) == 0 );

			check( rig.read( ) && rig.m_maps.maps( ).size( ) == 3 );
			const workshop_map_t& map = rig.m_maps.maps( )[ 1 ];
			check( map.m_name == "Laser Relay" && map.m_named && map.m_author == "Chell" && map.m_number == 11 );
			check( rig.m_maps.maps( )[ 0 ].m_coop && rig.m_maps.take_unnamed( 50 ).empty( ) );

			return check.m_passed;
		}

		// a name that comes before the folders were read isn't lost, and neither is its author's after it.
		bool test_early_names( ) {
			local_rig_t rig;
			if( !rig.start( ) )
				return false;

			map_t told       = make_map( 11, "Laser Relay", "" );
			told.m_author_id = 5;
			rig.m_maps.learn( told );
			rig.m_maps.learn_author( 5, "Chell" );

			if( !rig.read( ) )
				return false;

			const workshop_map_t& map = rig.m_maps.maps( )[ 1 ];

			return map.m_name == "Laser Relay" && map.m_author == "Chell";
		}

		// a downloaded map has its page's name, and is a coop map when its file says so.
		bool test_local_arrival( ) {
			local_rig_t rig;
			if( !rig.start( ) || !rig.read( ) )
				return false;

			// it comes while a scan runs that didn't see it yet.
			rig.m_maps.refresh( );
			rig.add( "data/workshop", "20", "new.bsp", make_bsp( "info_coop_spawn" ) );
			map_t told  = make_map( 20, "A new map", "Chell" );
			told.m_item = 99;
			rig.m_maps.arrived( told );

			const auto deadline = std::chrono::steady_clock::now( ) + std::chrono::seconds( 10 );
			while( rig.m_maps.file( 20 ).empty( ) && std::chrono::steady_clock::now( ) < deadline ) {
				std::this_thread::sleep_for( std::chrono::milliseconds( 1 ) );
				rig.m_maps.tick( );
			}

			for( const workshop_map_t& map : rig.m_maps.maps( ) ) {
				if( map.m_number == 20 )
					return map.m_coop && map.m_ours && map.m_name == "A new map" && map.m_item == 99;
			}

			return false;
		}

		// On this PC waits for the folders, has coop maps too, and takes names where the rows are.
		bool test_local_page( ) {
			local_rig_t rig;
			if( !rig.start( ) )
				return false;

			checks_t        check;
			WorkshopScreen& screen = rig.m_page.m_screen;
			rig.m_page.m_local     = &rig.m_maps;

			screen.open( );
			screen.show_list( list_t::on_this_pc );
			check( screen.map_count( ) == 0 && screen.note( )[ 0 ] );
			check( rig.read( ) && screen.map_count( ) == 3 && screen.map( 2 )->m_name == "relay" );

			map_t told  = make_map( 11, "A name before the others", "Chell" );
			told.m_item = 77;
			rig.m_maps.learn( told );
			rig.m_maps.tick( );
			check( screen.map( 2 )->m_name == "A name before the others" && screen.map( 2 )->m_author == "Chell" );

			// one that was deleted goes from the list.
			rig.add( "data/workshop", "17", "old.bsp", make_bsp( "info_player_start" ) );
			check( rig.read( ) && screen.map_count( ) == 4 );
			std::filesystem::remove_all( std::filesystem::u8path( rig.m_folder.path( ) ) / "data/workshop/maps/workshop/17" );
			check( rig.read( ) && screen.map_count( ) == 3 );

			// a map that came since is added at the end.
			rig.add( "portal2", "16", "new.bsp", make_bsp( "info_player_start" ) );
			check( rig.read( ) && screen.map_count( ) == 4 && screen.map( 3 )->m_id == 16 );

			return check.m_passed;
		}

		// an index that can't be read is an empty one.
		bool test_map_index( ) {
			index_t index;
			index[ 18000000000000000000u ] = { 77, 5, "A \"name\"", "Chell", "https://example.com/", true };

			const index_t read = read_index( write_index( index ) );
			if( read.size( ) != 1 )
				return false;

			const index_entry_t& entry = read.begin( )->second;
			const bool           same  = read.begin( )->first == 18000000000000000000u && entry.m_item == 77 &&
			                  entry.m_author_id == 5 && entry.m_name == "A \"name\"" && entry.m_author == "Chell" &&
			                  entry.m_picture == "https://example.com/" && entry.m_coop;

			return same && read_index( "" ).empty( ) && read_index( "[ 1 ]" ).empty( ) &&
			       read_index( R"({ "maps": { "x": { }, "0": 1 } })" ).empty( );
		}

		map_details_t make_details( std::uint64_t item, const char* description ) {
			map_details_t details;
			details.m_item        = item;
			details.m_description = description;

			return details;
		}

		// the card's texts are asked for once the player rests on a map, once for each, and not without Steam.
		bool test_page_details( ) {
			rig_t rig;
			if( !rig.start( ) || !rig.m_screen.open( ) )
				return false;

			checks_t        check;
			WorkshopScreen& screen = rig.m_screen;

			// moving past maps asks nothing.
			for( int step = 0; step < 5; ++step ) {
				screen.key( ui_key::down );
				rig.frame( );
			}

			check( rig.m_details_log.empty( ) && screen.about( ).m_waiting );
			rig.frame( WorkshopScreen::rest_seconds );
			rig.frame( WorkshopScreen::rest_seconds );
			check( rig.m_details_log == "6;" );

			// the answer comes when the player is on the next map already, which doesn't show it.
			screen.key( ui_key::down );
			screen.show_details( make_details( 6, "The sixth" ) );
			screen.show_comments( { 6, 0, {} } );
			check( !screen.about( ).m_described && !screen.about( ).m_commented );

			// back on it, nothing is asked again.
			screen.key( ui_key::up );
			check( text_is( screen.about( ).m_description, "The sixth" ) && screen.about( ).m_commented );
			rig.frame( WorkshopScreen::rest_seconds );
			check( rig.m_details_log == "6;" );

			// without Steam.
			screen.close( );
			rig.m_missing = "Steam can't be reached.";
			screen.open( );
			rig.frame( WorkshopScreen::rest_seconds );
			check( rig.m_details_log == "6;" && !screen.about( ).m_waiting && !screen.about( ).m_described );

			return check.m_passed;
		}

		constexpr test_t tests[]{
		    { "workshop no download", test_no_download },
		    { "workshop lists", test_lists },
		    { "workshop percent", test_percent },
		    { "workshop picture addresses", test_picture_addresses },
		    { "workshop picture decoding", test_picture_decoding },
		    { "workshop picture scaling", test_picture_scaling },
		    { "workshop picture loading", test_picture_loading },
		    { "workshop page keys", test_page_keys },
		    { "workshop page search", test_page_search },
		    { "workshop page answers", test_page_answers },
		    { "workshop page download", test_page_download },
		    { "workshop page account", test_page_account },
		    { "workshop page details", test_page_details },
		    { "workshop page offline", test_page_offline },
		    { "workshop page return", test_page_return },
		    { "workshop page over a map", test_page_over_map },
		    { "workshop page next", test_page_next },
		    { "workshop map names", test_map_names },
		    { "workshop local maps", test_local_maps },
		    { "workshop local arrival", test_local_arrival },
		    { "workshop local order", test_local_order },
		    { "workshop local names", test_local_names },
		    { "workshop early names", test_early_names },
		    { "workshop local page", test_local_page },
		    { "workshop map index", test_map_index },
		};
	}

	const add_tests_t add{ tests };
}

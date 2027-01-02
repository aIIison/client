#include "workshop_commands.h"

#include "../workshop_page.h"
#include "bridge/engine_bridge.h"
#include "client.h"
#include "console.h"
#include "workshop/local_maps.h"
#include "workshop/map_download.h"
#include "workshop/steam_details.h"
#include "workshop/steam_lists.h"

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <string>
#include <utility>
#include <vector>

namespace p2sr::workshop {
	namespace {
		// the maps p2sr_test_workshop puts in Steam's lists, by their number.
		std::vector< std::uint64_t > g_test_maps;

		// gives the page the maps at once, and Steam no question.
		std::uint64_t answer_test_maps( ) {
			WorkshopScreen& page = g_client.get< WorkshopScreen >( );

			answer_t answer;
			answer.m_number = tests::WorkshopPage{ page }.request( );

			for( std::uint64_t number : g_test_maps ) {
				map_t map;
				map.m_id   = number;
				map.m_name = "Map " + std::to_string( number );

				answer.m_maps.push_back( std::move( map ) );
			}

			page.show_answer( std::move( answer ) );

			return sdk::k_UGCQueryHandleInvalid;
		}

		std::uint64_t query_player( sdk::ISteamUGC*, std::uint32_t, std::int32_t, std::int32_t, std::int32_t, std::uint32_t,
		                            std::uint32_t, std::uint32_t ) {
			return answer_test_maps( );
		}

		std::uint64_t query_all( sdk::ISteamUGC*, std::int32_t, std::int32_t, std::uint32_t, std::uint32_t, std::uint32_t ) {
			return answer_test_maps( );
		}

		// Steam's library, but every list has the test's maps, and nothing is asked of Steam or told to it.
		steam_functions_t test_steam( ) {
			steam_functions_t steam = find_steam_functions( );

			// the lists and the names.
			steam.m_logged_on    = []( sdk::ISteamUser* ) { return true; };
			steam.m_ask_name     = []( sdk::ISteamFriends*, std::uint64_t, bool ) { return true; };
			steam.m_query_player = &query_player;
			steam.m_query_all    = &query_all;
			steam.m_query_items  = []( sdk::ISteamUGC*, std::uint64_t*, std::uint32_t ) { return sdk::k_UGCQueryHandleInvalid; };

			// the player's own account: without a call no answer comes.
			steam.m_subscribed_count = []( sdk::ISteamUGC* ) { return std::uint32_t{ }; };
			steam.m_subscribe        = []( sdk::ISteamUGC*, std::uint64_t ) { return std::uint64_t{ }; };
			steam.m_unsubscribe      = []( sdk::ISteamUGC*, std::uint64_t ) { return std::uint64_t{ }; };
			steam.m_vote             = []( sdk::ISteamUGC*, std::uint64_t, bool ) { return std::uint64_t{ }; };
			steam.m_read_vote        = []( sdk::ISteamUGC*, std::uint64_t ) { return std::uint64_t{ }; };

			return steam;
		}

		// p2sr_test_workshop <number>...: Steam's lists on the Workshop page have these maps, and nothing is asked of Steam
		// (tests/game/workshop_page.cfg).
		void test_workshop_command( const sdk::CCommand& command ) {
			g_test_maps.clear( );

			for( int index = 1; index < command.ArgC( ); ++index )
				g_test_maps.push_back( std::strtoull( command.Arg( index ), nullptr, 10 ) );

			const steam_functions_t steam = test_steam( );
			g_client.get< SteamDetails >( ).connect( steam );
			const bool listed = g_client.get< WorkshopScreen >( ).installed( ) && g_client.get< SteamLists >( ).connect( steam );

			// nor does the page download one.
			g_client.get< MapDownload >( ).connect( { } );

			console_print( listed ? "[p2sr] workshop page: %u maps for a test\n" : "[p2sr] workshop page: couldn't take %u maps\n",
			               static_cast< unsigned >( g_test_maps.size( ) ) );
		}

		// p2sr_test_workshop_download [number bytes]: downloads a map through Steam into the client's own folder, or prints
		// how far that is (tests/game/workshop_download.cfg).
		void test_workshop_download_command( const sdk::CCommand& command ) {
			MapDownload& download = g_client.get< MapDownload >( );

			if( command.ArgC( ) > 2 ) {
				map_t map;
				map.m_id   = std::strtoull( command.Arg( 1 ), nullptr, 10 );
				map.m_size = std::strtoll( command.Arg( 2 ), nullptr, 10 );
				map.m_name = "Test map";

				console_print( download.start( map ) ? "[p2sr] workshop download: started\n"
				                                     : "[p2sr] workshop download: couldn't start\n" );
				return;
			}

			download_t shown{ };
			download.read( shown );

			const char* state{ "none" };
			if( shown.m_state != download_t::state_t::none )
				state = shown.m_state == download_t::state_t::running ? "running" : "ended";

			console_print( "[p2sr] workshop download: %s, %lld of %lld bytes, file %s, problem %s\n", state,
			               static_cast< long long >( shown.m_received ), static_cast< long long >( shown.m_total ),
			               shown.m_file[ 0 ] ? shown.m_file : "none", shown.m_problem[ 0 ] ? shown.m_problem : "none" );
		}

		// p2sr_test_workshop_page: what the page shows.
		void test_workshop_page_command( const sdk::CCommand& ) {
			const WorkshopScreen&     screen = g_client.get< WorkshopScreen >( );
			const tests::WorkshopPage page{ screen };
			const map_t* const        marked = page.map( page.marked( ) );

			console_print( "[p2sr] workshop page: %s, list %d, %u maps, marked %s, file %s, PB %s\n",
			               screen.showing( ) ? "open" : "closed", static_cast< int >( page.list( ) ),
			               static_cast< unsigned >( page.map_count( ) ), marked ? marked->m_name.c_str( ) : "none",
			               marked ? marked->m_file.c_str( ) : "none", page.card( ).m_pb );

			// what Steam said about the marked one.
			const MapAbout::shown_t& about = page.about( );

			console_print( "[p2sr] workshop card: described %d, %u comments, subscribers %s\n", about.m_described ? 1 : 0,
			               static_cast< unsigned >( about.m_row_count ), about.m_subscribers );

			// the maps on this PC.
			const std::vector< workshop_map_t >& here = g_client.get< LocalMaps >( ).maps( );

			const auto coop = std::count_if( here.begin( ), here.end( ),
			                                 []( const workshop_map_t& map ) { return map.m_coop; } );
			const auto item = std::count_if( here.begin( ), here.end( ),
			                                 []( const workshop_map_t& map ) { return map.m_item != 0; } );

			console_print( "[p2sr] workshop maps on this PC: %u, %u for coop, %u with a page on the Workshop\n",
			               static_cast< unsigned >( here.size( ) ), static_cast< unsigned >( coop ),
			               static_cast< unsigned >( item ) );
		}
	}

	WorkshopCommands::WorkshopCommands( ) : SelfAdding{ "workshop_commands", stage_t::mods } {
	}

	void WorkshopCommands::first_frame( ) {
		if( !client( ).test_mode( ) )
			return;

		game( ).add_command( "p2sr_test_workshop",
		                     "Fill the Workshop page's lists with these maps, without asking Steam (test mode only): "
		                     "p2sr_test_workshop <number>...",
		                     &test_workshop_command );

		game( ).add_command( "p2sr_test_workshop_download",
		                     "Download a workshop map through Steam, or print how far it is (test mode only): "
		                     "p2sr_test_workshop_download [<number> <bytes>].",
		                     &test_workshop_download_command );

		game( ).add_command( "p2sr_test_workshop_page", "Print what the Workshop page shows (test mode only).",
		                     &test_workshop_page_command );
	}
}

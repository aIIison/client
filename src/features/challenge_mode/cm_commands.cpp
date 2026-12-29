#include "bridge/engine_bridge.h"
#include "client.h"
#include "cm_model.h"
#include "cm_screen.h"
#include "console.h"

#include <cstddef>
#include <cstdint>

// the challenge mode browser's console commands, for development and the game tests.
namespace p2sr::cm {
	namespace {
		// p2sr_cm_play <map>: the browser's Play for one chamber (tests/game/cm_browser.cfg).
		void play_command( const sdk::CCommand& command ) {
			const char* map     = command.Arg( 1 );
			const bool  started = g_client.get< CmScreen >( ).play_map( map );

			console_print( started ? "[p2sr] cm browser: playing %s\n" : "[p2sr] cm browser: %s couldn't start\n",
			               map );
		}

		// the browser's Board tab, on the chamber of map.
		bool open_board( const char* map ) {
			CmScreen&          browser = g_client.get< CmScreen >( );
			const std::int32_t index   = map_index( map );

			if( index < 0 || !browser.open( ) )
				return false;

			browser.select_chamber( index );
			browser.panel( ).show_board( true );

			return true;
		}

		// how many of a board's runners have a Steam id, and how many of those show a picture.
		struct runner_counts_t {
			unsigned m_known;
			unsigned m_friends;
			unsigned m_friend_pictures;
			unsigned m_stranger_pictures;
		};

		void count_runner( const boards::board_row_t& row, std::size_t runner, runner_counts_t& counts ) {
			if( row.m_ids[ runner ] == 0 )
				return;

			const bool is_friend   = row.m_friends[ runner ];
			const bool has_picture = row.m_avatars[ runner ][ 0 ] != '\0';

			++counts.m_known;

			if( is_friend )
				++counts.m_friends;

			if( has_picture )
				++( is_friend ? counts.m_friend_pictures : counts.m_stranger_pictures );
		}

		// p2sr_test_board_pictures [map]: counts the board's rows and their Steam pictures, on that
		// chamber's Board tab when a map is given (tests/game/board_avatars.cfg).
		void test_board_pictures_command( const sdk::CCommand& command ) {
			const bool has_map = command.ArgC( ) > 1;

			if( has_map && !open_board( command.Arg( 1 ) ) ) {
				console_print( "[p2sr] board pictures: couldn't open the browser on %s\n", command.Arg( 1 ) );
				return;
			}

			// a coop row has two runners.
			const boards::board_panel_t& board = g_client.get< CmScreen >( ).panel( ).board_panel( );
			runner_counts_t              counts{ };

			for( std::size_t row = 0; row < board.m_count; ++row ) {
				count_runner( board.m_rows[ row ], 0, counts );
				count_runner( board.m_rows[ row ], 1, counts );
			}

			console_print( "[p2sr] board pictures: %u rows, %u runners with a Steam id, %u friends (%u with a "
			               "picture), %u others (%u with a picture)\n",
			               static_cast< unsigned >( board.m_count ), counts.m_known, counts.m_friends,
			               counts.m_friend_pictures, counts.m_known - counts.m_friends, counts.m_stranger_pictures );
		}
	}

	void CmScreen::first_frame( ) {
		game( ).add_command( "p2sr_cm_play", "Play a chamber through the challenge mode browser: p2sr_cm_play <map>.",
		                     &play_command );

		// only for a scripted check.
		if( client( ).test_mode( ) )
			game( ).add_command( "p2sr_test_board_pictures",
			                     "Open the browser's Board tab on a chamber and count its rows' pictures (test mode "
			                     "only): p2sr_test_board_pictures [map].",
			                     &test_board_pictures_command );
	}
}

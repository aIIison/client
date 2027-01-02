#include "challenge_mode_commands.h"

#include "../private_member.h"
#include "bridge/engine_bridge.h"
#include "challenge_mode/cm_screen.h"
#include "client.h"
#include "console.h"

#include <cstddef>
#include <cstdint>

namespace p2sr::cm {
	namespace {
		// the browser's panel, and what the board of the picked chamber shows there.
		ChamberPanel CmScreen::* g_panel{ };
		boards::board_panel_t ChamberPanel::* g_board{ };
	}
}

namespace p2sr::tests {
	template struct private_member_t< cm::g_panel, &cm::CmScreen::m_panel >;
	template struct private_member_t< cm::g_board, &cm::ChamberPanel::m_panel >;
}

namespace p2sr::cm {
	namespace {
		// the browser's Board tab, on the chamber of map.
		bool open_board( const char* map ) {
			CmScreen&          browser = g_client.get< CmScreen >( );
			const std::int32_t index   = map_index( map );

			if( index < 0 || !browser.open( ) )
				return false;

			browser.select_chamber( index );
			( browser.*g_panel ).show_board( true );

			return true;
		}

		// p2sr_test_board_pictures [map]: counts the board's rows and their Steam pictures, on that
		// chamber's Board tab when a map is given (tests/game/board_avatars.cfg).
		void board_pictures_command( const sdk::CCommand& command ) {
			const bool has_map = command.ArgC( ) > 1;

			if( has_map && !open_board( command.Arg( 1 ) ) ) {
				console_print( "[p2sr] board pictures: couldn't open the browser on %s\n", command.Arg( 1 ) );
				return;
			}

			const boards::board_panel_t& board = ( g_client.get< CmScreen >( ).*g_panel ).*g_board;
			unsigned                     known{ };
			unsigned                     pictures{ };

			for( std::size_t row = 0; row < board.m_count; ++row ) {
				const boards::board_row_t& shown = board.m_rows[ row ];

				// a coop row has two runners.
				for( std::size_t runner = 0; runner < 2; ++runner ) {
					if( shown.m_ids[ runner ] == 0 )
						continue;

					++known;
					pictures += shown.m_avatars[ runner ][ 0 ] != '\0' ? 1 : 0;
				}
			}

			console_print( "[p2sr] board pictures: %u rows, %u runners with a Steam id, %u with a picture\n",
			               static_cast< unsigned >( board.m_count ), known, pictures );
		}
	}

	ChallengeModeCommands::ChallengeModeCommands( ) : SelfAdding{ "challenge_mode_commands", stage_t::mods } {
	}

	void ChallengeModeCommands::first_frame( ) {
		if( !client( ).test_mode( ) )
			return;

		game( ).add_command( "p2sr_test_board_pictures",
		                     "Open the browser's Board tab on a chamber and count its rows' pictures (test mode "
		                     "only): p2sr_test_board_pictures [map].",
		                     &board_pictures_command );
	}
}

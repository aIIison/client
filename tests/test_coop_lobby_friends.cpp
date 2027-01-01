#include "coop/coop_lobby_screen.h"
#include "coop_lobby_test_support.h"
#include "screen_input.h"
#include "tests.h"

#include <cstring>

// the coop lobby's friend list following Steam while it is open.
namespace p2sr::tests {
	namespace {
		// who Steam lists, changed by the test.
		lobby_friend_t steam[ 3 ]{ };
		std::size_t    steam_count{ };
		int            steam_asks{ };

		std::size_t list_steam( void*, lobby_friend_t* out, std::size_t ) {
			++steam_asks;

			for( std::size_t at = 0; at < steam_count; ++at )
				out[ at ] = steam[ at ];

			return steam_count;
		}

		bool test_friends_refresh( ) {
			Ui                          ui;
			Events                      events;
			game_state_t                game{ };
			lobby_log_t                 log;
			coop_lobby::CoopLobbyScreen screen;

			coop_lobby::coop_lobby_actions_t actions = log.actions( );
			actions.m_friends                        = list_steam;

			steam[ 0 ]  = { 1, "Atlas", true };
			steam[ 1 ]  = { 2, "P-body", false };
			steam_count = 2;
			steam_asks  = 0;

			screen.switch_to( true );
			if( !screen.install( { &ui, &events, &game, actions, nullptr } ) || !screen.open( "mp_coop_fling_1" ) )
				return false;

			const auto  frame = [ & ]( float seconds ) { events.dispatch( frame_event_t{ 0, seconds, &game } ); };
			const float due   = coop_lobby::CoopLobbyScreen::friend_seconds;

			// F, Down: the keys are on P-body. Steam isn't asked again before it is time.
			screen.key( ui_key::f );
			screen.key( ui_key::down );
			frame( 1.0f );
			const bool waits = steam_asks == 1 && screen.friend_focus( ) == 1;

			// an unchanged list changes nothing.
			frame( due );
			const auto* rows = screen.friends( );
			const bool  same = steam_asks == 2 && screen.friend_focus( ) == 1 && rows[ 1 ].m_place == 1;

			// a friend comes before the others: everyone keeps their row, and the keys stay on P-body.
			steam[ 0 ]  = { 3, "Chell", true };
			steam[ 1 ]  = { 1, "Atlas", true };
			steam[ 2 ]  = { 2, "P-body", false };
			steam_count = 3;
			frame( due );
			const bool came = screen.friend_count( ) == 3 && screen.friend_focus( ) == 2 && rows[ 1 ].m_place == 2 &&
			                  std::strcmp( rows[ 2 ].m_name, "Chell" ) == 0 && rows[ 2 ].m_place == 0;

			// P-body goes offline: the row stays, gone, and the keys go to the nearest one.
			steam_count = 2;
			frame( due );
			const bool went = screen.friend_count( ) == 2 && rows[ 1 ].m_gone && screen.friend_focus( ) == 1 &&
			                  !screen.invite( 1 );

			// closed, Steam is left alone.
			screen.close( );
			const int asks = steam_asks;
			frame( due );
			const bool closed = steam_asks == asks;

			return waits && same && came && went && closed;
		}

		constexpr test_t tests[]{
		    { "coop lobby friends refresh", &test_friends_refresh },
		};
	}

	const add_tests_t add{ tests };
}

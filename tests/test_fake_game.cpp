#include "bridge/engine_bridge.h"
#include "client.h"
#include "fake_game/test_client.h"
#include "practice/button_stick.h"
#include "tests.h"

// the fake game and the client that the other tests put one class in.
namespace p2sr::tests {
	namespace {
		using practice::ButtonStick;

		// each client has a game of its own. one that isn't a test's has none.
		bool test_fake_games_apart( ) {
			TestClient   host;
			TestClient   guest;
			const Client bare;

			const bool taken = host.client( ).run_command( "say hello" ) && !bare.game( ).run_command( "say hello" );
			return taken && host.game( ).m_commands.size( ) == 1 && guest.game( ).m_commands.empty( );
		}

		// what it starts follows its row and the mode, and is out again after stop( ).
		bool test_client_starts_one( ) {
			TestClient         client;
			const ButtonStick& stick = client.get< ButtonStick >( );

			// a practice feature, so off in run mode.
			const bool started = client.start< ButtonStick >( ) && stick.works( ) && !stick.on( );

			client.client( ).apply_mode( run_mode_t::practice );
			const bool on = stick.on( );

			client.stop( );
			return started && on && !stick.works( ) && !stick.on( );
		}

		constexpr test_t tests[]{
		    { "fake games apart", test_fake_games_apart },
		    { "test client starts one class", test_client_starts_one },
		};
	}

	const add_tests_t add{ tests };
}

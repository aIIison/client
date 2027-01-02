#include "fake_game/test_client.h"
#include "run/map_start.h"
#include "tests.h"

#include <string>
#include <vector>

namespace p2sr::tests {
	namespace {
		using map_start::MapStart;
		using lines_t = std::vector< std::string >;

		// in an online level, as the host or the guest.
		void play_online( FakeGame& game, coop_role_t role ) {
			game.enter( "mp_coop_race_2" );
			game.m_state.m_coop_role = role;
			game.m_commands.clear( );
		}

		// whether a start from an online level leaves that first, and loads its map once, at the second frame of the menu.
		bool waits_for_menu( TestClient& client, const char* load ) {
			FakeGame&     game = client.game( );
			const lines_t left{ "disconnect" };
			const lines_t loaded{ "disconnect", load };

			client.frame( );
			const bool in_level = game.m_commands == left;

			game.leave( );
			client.frame( );
			const bool first_frame = game.m_commands == left;

			client.frame( );
			const bool starts = game.m_commands == loaded;

			client.frame( );
			client.frame( );

			return in_level && first_frame && starts && game.m_commands == loaded;
		}

		// the end of an online session disconnects once more, and would take a map with it that starts at once.
		bool test_start_from_online_level( ) {
			TestClient client;
			if( !client.start< MapStart >( ) )
				return false;

			MapStart& start = client.get< MapStart >( );

			play_online( client.game( ), coop_role_t::host );
			const bool host = start.start_solo_coop( "mp_coop_doors" ) && waits_for_menu( client, "ss_map mp_coop_doors" );

			play_online( client.game( ), coop_role_t::guest );
			const bool guest = start.start_solo_coop( "mp_coop_doors" ) && waits_for_menu( client, "ss_map mp_coop_doors" );

			play_online( client.game( ), coop_role_t::host );
			const bool single = start.start_map( "sp_a1_intro1", false ) && waits_for_menu( client, "map sp_a1_intro1" );

			return host && guest && single;
		}

		// everywhere else it starts at once, and takes the place of one that still waits.
		bool test_start_at_once( ) {
			TestClient client;
			if( !client.start< MapStart >( ) )
				return false;

			MapStart& start = client.get< MapStart >( );
			FakeGame& game  = client.game( );

			game.enter( "sp_a1_intro2" );
			const bool level = start.start_solo_coop( "mp_coop_doors" ) &&
			                   game.m_commands == lines_t{ "disconnect; ss_map mp_coop_doors" };

			play_online( game, coop_role_t::host );
			const bool waits = start.start_solo_coop( "mp_coop_doors" );

			game.leave( );
			const bool other = start.start_map( "sp_a1_intro1", false );
			client.frame( );
			client.frame( );

			return level && waits && other && game.m_commands == lines_t{ "disconnect", "disconnect; map sp_a1_intro1" };
		}

		constexpr test_t tests[]{
		    { "map start from an online level", test_start_from_online_level },
		    { "map start at once", test_start_at_once },
		};
	}

	const add_tests_t add{ tests };
}

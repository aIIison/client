#include "test_drive.h"

#include "bridge/engine_bridge.h"
#include "bridge/unhurt_robots.h"
#include "client.h"
#include "client_callbacks.h"
#include "command_arguments.h"
#include "console.h"
#include "recorded_partner.h"
#include "text.h"

#include <cstdint>
#include <string>

// what a driven player asks of the client, and its commands. all of it exists in test mode only.
namespace p2sr::recorded_partner {
	namespace {
		// the player, and the run's length when it is given.
		bool read_drive( const sdk::CCommand& command, std::int32_t& player, std::int32_t& ticks ) {
			if( command.ArgC( ) < 3 || command.ArgC( ) > 5 )
				return false;

			if( !parse_whole( command.Arg( 1 ), player ) )
				return false;

			// the length may be left out.
			if( command.ArgC( ) < 4 )
				return true;

			return parse_whole( command.Arg( 3 ), ticks ) && ticks >= 0;
		}

		// p2sr_test_drive <player> <demo> [run ticks] [other demo] | off: from the next start of the demo's
		// map, the player plays its inputs as the recorded partner does, and reads the other robot's demo too
		// when given (tests/game/test_drive_coop.cfg).
		void test_drive_command( const sdk::CCommand& command ) {
			TestDrive& drive = g_client.get< TestDrive >( );

			if( argument_is( command, 1, "off" ) ) {
				drive.stop( );
				return;
			}

			// who, and for how long?
			std::int32_t player{ };
			std::int32_t ticks{ };

			if( !read_drive( command, player, ticks ) ) {
				console_print( "[p2sr] usage: p2sr_test_drive <0|1> <demo file> [run ticks] [the other robot's "
				               "demo file] | off\n" );

				return;
			}

			// from which demos?
			const std::string& folder = g_client.user_data( );
			const std::string  demo   = path_in( folder, command.Arg( 2 ) );
			std::string        other_demo;

			if( command.ArgC( ) == 5 )
				other_demo = path_in( folder, command.Arg( 4 ) );

			drive.drive( player, demo, ticks, other_demo );
		}

		// p2sr_test_drive_hold <player> <ticks into the run> <ticks>: the player waits that
		// long there, slower than its run, so the partner has to wait for it.
		void test_drive_hold_command( const sdk::CCommand& command ) {
			std::int32_t player{ };
			std::int32_t into{ };
			std::int32_t ticks{ };

			const bool numbers = parse_whole( command.Arg( 1 ), player ) && parse_whole( command.Arg( 2 ), into ) &&
			                     parse_whole( command.Arg( 3 ), ticks );

			if( command.ArgC( ) != 4 || !numbers ) {
				console_print( "[p2sr] usage: p2sr_test_drive_hold <0|1> <ticks into the run> <ticks>\n" );
				return;
			}

			g_client.get< TestDrive >( ).hold( player, into, ticks );
		}

		// p2sr_test_drive_miss <player> <ticks into the run> [back to] [then back to]: the player falls there once, stands
		// on an earlier tick of its run and goes on from there, or from one before that (partner_recover_fling.cfg).
		// without one, a player who recovers gets up by itself (amc_full_run.ps1).
		void test_drive_miss_command( const sdk::CCommand& command ) {
			std::int32_t player{ };
			std::int32_t into{ };
			std::int32_t back{ -1 };
			std::int32_t again{ -1 };

			const std::int32_t given   = command.ArgC( );
			const bool         numbers = parse_whole( command.Arg( 1 ), player ) && parse_whole( command.Arg( 2 ), into );
			const bool         returns = given < 4 || ( parse_whole( command.Arg( 3 ), back ) && back >= 0 );
			const bool         further = given < 5 || ( parse_whole( command.Arg( 4 ), again ) && again >= 0 );

			if( given < 3 || given > 5 || !numbers || !returns || !further ) {
				console_print( "[p2sr] usage: p2sr_test_drive_miss <0|1> <ticks into the run> [back to] [then back to]\n" );
				return;
			}

			g_client.get< TestDrive >( ).miss( player, into, back, again );
		}

		// p2sr_test_drive_swap_portals <0|1>: each portal comes from the other button, so the
		// partner sees the other colour (tests/game/partner_links_flings.cfg).
		void test_drive_swap_portals_command( const sdk::CCommand& command ) {
			g_client.get< TestDrive >( ).swap_portals( !argument_is( command, 1, "0" ) );
		}

		// p2sr_test_drive_adaptive <0|1>: the players wait on their run's links, as a
		// runner would (tests/game/partner_full_runs.ps1).
		void test_drive_adaptive_command( const sdk::CCommand& command ) {
			g_client.get< TestDrive >( ).adapt( !argument_is( command, 1, "0" ) );
		}

		// p2sr_test_drive_recover <0|1>: the players go back in their run when they have to, as a person would
		// (tests/game/amc_full_run.ps1).
		void test_drive_recover_command( const sdk::CCommand& command ) {
			g_client.get< TestDrive >( ).recover( !argument_is( command, 1, "0" ) );
		}

		// p2sr_test_drive_in_way <0|1>: the players stop at the partner and make no room for it, as a person may
		// (tests/game/partner_full_runs.ps1).
		void test_drive_in_way_command( const sdk::CCommand& command ) {
			g_client.get< TestDrive >( ).stand_in_way( !argument_is( command, 1, "0" ) );
		}
	}

	void TestDrive::install( ) {
		if( client( ).test_mode( ) && !install( client_sources( ) ) )
			fail( "there is no room for its listeners" );
	}

	// it is driven the way the partner is.
	test_drive_sources_t TestDrive::client_sources( ) const {
		const sources_t partner = get< RecordedPartner >( ).client_sources( );

		// the partner's own engine side, but this player can die.
		test_drive_sources_t sources{ };
		sources.m_replay              = replay_sources( partner );
		sources.m_replay.m_set_damage = nullptr;
		sources.m_timer_ticks         = partner.m_timer_ticks;
		sources.m_run_start_waits     = partner.m_run_start_waits;

		// what it follows, and where the demos and maps are.
		sources.m_events    = &events( );
		sources.m_user_data = client( ).user_data( ).c_str( );
		sources.m_game_root = &Client::game_root;

		// the player it drives.
		sources.m_player = engine_callback< &EngineBridge::server_player >;
		sources.m_drawn  = engine_callback< &EngineBridge::drawn_view >;

		// the partner beside it.
		sources.m_partner_slot  = component_callback< &RecordedPartner::slot >;
		sources.m_partner_clock = component_callback< &RecordedPartner::run_clock >;

		// a full run's level is over for both.
		sources.m_level_over = component_callback< &RecordedPartner::level_over >;

		// and it gets out of the partner's way.
		sources.m_partner_blocked = component_callback< &RecordedPartner::blocked_by_player >;

		// what a player would notice of it.
		sources.m_partner     = component_callback< &RecordedPartner::replay >;
		sources.m_deadly_hits = &UnhurtRobots::deadly_hits;

		return sources;
	}

	void TestDrive::first_frame( ) {
		if( !client( ).test_mode( ) )
			return;

		game( ).add_command(
		    "p2sr_test_drive",
		    "Drive a player from a demo's inputs from the next level start (test mode only): p2sr_test_drive <0|1> "
		    "<demo file> [run ticks] [the other robot's demo file] | off.",
		    &test_drive_command );

		game( ).add_command(
		    "p2sr_test_drive_hold",
		    "Make a driven player wait (test mode only): p2sr_test_drive_hold <0|1> <ticks into the run> <ticks>.",
		    &test_drive_hold_command );

		game( ).add_command( "p2sr_test_drive_miss",
		                     "Make a driven player miss once (test mode only): p2sr_test_drive_miss <0|1> <ticks into the "
		                     "run> [back to] [then back to].",
		                     &test_drive_miss_command );

		game( ).add_command(
		    "p2sr_test_drive_swap_portals",
		    "Exchange the driven players' portal buttons (test mode only): p2sr_test_drive_swap_portals <0|1>.",
		    &test_drive_swap_portals_command );

		game( ).add_command( "p2sr_test_drive_adaptive",
		                     "Drive the players on the adaptive clock (test mode only): p2sr_test_drive_adaptive <0|1>.",
		                     &test_drive_adaptive_command );

		game( ).add_command(
		    "p2sr_test_drive_recover",
		    "Let the driven players go back in their run (test mode only): p2sr_test_drive_recover <0|1>.",
		    &test_drive_recover_command );

		game( ).add_command(
		    "p2sr_test_drive_in_way",
		    "Let the driven players stand in the partner's way (test mode only): p2sr_test_drive_in_way <0|1>.",
		    &test_drive_in_way_command );
	}
}

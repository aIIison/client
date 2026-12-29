#include "recorded_partner.h"

#include "bridge/engine_bridge.h"
#include "client.h"
#include "client/command_arguments.h"
#include "console.h"
#include "text.h"
#include "ticks.h"

#include <cstdint>

// the recorded partner's commands, for the game tests.
namespace p2sr::recorded_partner {
	namespace {
		void print_gate( const demos::gate_t& gate, std::int32_t run_start ) {
			// when, counted from the run's start.
			const std::int32_t open    = gate.m_open - run_start;
			const double       seconds = static_cast< double >( open ) / static_cast< double >( ticks_per_second );
			const vector_t&    at      = gate.m_position;

			// which demos saw it.
			const char* blue   = ( gate.m_seen & demos::seen_by_blue ) ? "blue " : "";
			const char* orange = ( gate.m_seen & demos::seen_by_orange ) ? "orange" : "";

			console_print( "[p2sr] partner gate: %s %s open %d (%d into the run, %.2f s) close %d at %.0f "
			               "%.0f %.0f owner %d seen %s%s\n",
			               demos::gate_kind_name( gate.m_kind ), gate.m_name, gate.m_open, open, seconds, gate.m_close,
			               static_cast< double >( at.m_x ), static_cast< double >( at.m_y ),
			               static_cast< double >( at.m_z ), gate.m_owner, blue, orange );
		}

		// p2sr_partner_gates: the gates of the partner's run, as read from both of its demos.
		void partner_gates_command( const sdk::CCommand& ) {
			const replay_demo_t& demo = g_client.get< RecordedPartner >( ).replay_demo( );

			console_print( "[p2sr] partner gates: %zu on %s, the run from server tick %d\n", demo.m_gates.size( ),
			               demo.m_map, demo.m_run_start );

			for( const demos::gate_t& gate : demo.m_gates )
				print_gate( gate, demo.m_run_start );
		}

		// p2sr_test_partner_hold <ticks into the run> <ticks>: the partner stands that long there,
		// so the player gets ahead of it (tests/game/partner_links_flings_standing.cfg).
		void test_partner_hold_command( const sdk::CCommand& command ) {
			std::int32_t into{ };
			std::int32_t ticks{ };

			const bool understood = command.ArgC( ) == 3 && parse_whole( command.Arg( 1 ), into ) &&
			                        parse_whole( command.Arg( 2 ), ticks );

			if( !understood ) {
				console_print( "[p2sr] usage: p2sr_test_partner_hold <ticks into the run> <ticks>\n" );
				return;
			}

			g_client.get< RecordedPartner >( ).test_hold( into, ticks );
		}

		// p2sr_test_partner_recover <0|1>: the partner may go back in its run, from the next level start on.
		void test_partner_recover_command( const sdk::CCommand& command ) {
			std::int32_t on{ };

			if( command.ArgC( ) != 2 || !parse_whole( command.Arg( 1 ), on ) ) {
				console_print( "[p2sr] usage: p2sr_test_partner_recover <0|1>\n" );
				return;
			}

			g_client.get< RecordedPartner >( ).set_recovers( on != 0 );
		}

		// p2sr_test_partner_back <ticks into the run>: the partner goes back there and plays on
		// (tests/game/partner_recover_back.cfg).
		void test_partner_back_command( const sdk::CCommand& command ) {
			std::int32_t into{ };

			if( command.ArgC( ) != 2 || !parse_whole( command.Arg( 1 ), into ) ) {
				console_print( "[p2sr] usage: p2sr_test_partner_back <ticks into the run>\n" );
				return;
			}

			g_client.get< RecordedPartner >( ).test_back( into );
		}
	}

	void RecordedPartner::first_frame( ) {
		if( !client( ).test_mode( ) )
			return;

		game( ).add_command( "p2sr_partner_gates", "Print the recorded partner's run's gates (test mode only).",
		                     &partner_gates_command );

		game( ).add_command(
		    "p2sr_test_partner_hold",
		    "Make the recorded partner wait (test mode only): p2sr_test_partner_hold <ticks into the run> <ticks>.",
		    &test_partner_hold_command );

		game( ).add_command( "p2sr_test_partner_recover",
		                     "Let the recorded partner go back in its run, from the next level start (test mode only): "
		                     "p2sr_test_partner_recover <0|1>.",
		                     &test_partner_recover_command );

		game( ).add_command( "p2sr_test_partner_back",
		                     "Send the recorded partner back in its run (test mode only): p2sr_test_partner_back <ticks "
		                     "into the run>.",
		                     &test_partner_back_command );
	}
}

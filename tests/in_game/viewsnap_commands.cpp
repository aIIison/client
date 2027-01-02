#include "viewsnap_commands.h"

#include "../private_member.h"
#include "../report_test_support.h"
#include "../snap_counts.h"
#include "bridge/engine_bridge.h"
#include "client.h"
#include "command_arguments.h"
#include "console.h"
#include "latency/mouse_reads.h"
#include "settings/held_values.h"
#include "viewsnaps/viewsnaps.h"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>

namespace p2sr::viewsnaps {
	namespace {
		// the armed snap: its place in the route, the turn, and what it set.
		std::int32_t Viewsnaps::* g_armed{ };
		snap_step_t Viewsnaps::* g_step{ };
		snap_values_t Viewsnaps::* g_values{ };
	}
}

namespace p2sr::tests {
	template struct private_member_t< viewsnaps::g_armed, &viewsnaps::Viewsnaps::m_armed >;
	template struct private_member_t< viewsnaps::g_step, &viewsnaps::Viewsnaps::m_step >;
	template struct private_member_t< viewsnaps::g_values, &viewsnaps::Viewsnaps::m_values >;
}

namespace p2sr::viewsnaps {
	namespace {
		// -- status --

		std::string variable_text( const char* name ) {
			float value{ };
			g_client.variable_value( name, value );

			return value_text( value );
		}

		// the player's own mouse values, which Reset mouse gives back.
		std::string saved_values( ) {
			using settings::HeldValues;

			HeldValues& held = g_client.get< HeldValues >( );
			std::string values;

			for( const char* name : { "sensitivity", "m_yaw", "m_customaccel", "m_rawinput" } ) {
				if( !values.empty( ) )
					values += " ";

				values += held.without( HeldValues::viewsnap, settings::held_kind_t::option, name );
			}

			return values;
		}

		void print_status( const Viewsnaps& snaps ) {
			const snap_route_t* const route  = snaps.route( );
			const bool                armed  = snaps.armed( );
			const snap_values_t       values = armed ? snaps.*g_values : snap_values_t{ };

			// the map's route, and the counts that the armed snap needs.
			char line[ 512 ];
			std::snprintf( line, sizeof( line ), "%s, %zu routes, route %s, armed %d of %zu, needs %d %d counts",
			               snaps.on( ) ? "on" : "off", snaps.routes( ).size( ), route ? route->m_name.c_str( ) : "none",
			               snaps.*g_armed + 1, route ? route->m_steps.size( ) : 0, values.m_counts_x,
			               values.m_counts_y );
			std::string text = line;

			// the mouse as the game has it now, and as the player gets it back.
			const CountDivider& divider = g_client.get< MouseReads >( ).mouse( ).count_divider( );
			text += ", sensitivity " + variable_text( "sensitivity" ) + " m_yaw " + variable_text( "m_yaw" );
			text += ", saved " + ( armed ? saved_values( ) : "none" );
			text += ", divider " + std::to_string( divider.divider_x( ) ) + " " + std::to_string( divider.divider_y( ) );

			const Config& config = g_client.config( );
			text += config.toggle( config.find( auto_divider_setting ) ) ? ", auto on" : ", auto off";

			// not only at the level's start, which comes after the first counts.
			if( tests::states_of( snaps )[ "viewsnap_armed" ].rfind( "by_load", 0 ) == 0 )
				text += ", armed at the map load";

			console_print( "[p2sr] viewsnap: %s\n", text.c_str( ) );
		}

		// -- divide --

		// what the game makes of these reads of the mouse, an x and a y each, and where they turn the armed snap's view.
		void print_divided( const Viewsnaps& snaps, const sdk::CCommand& command ) {
			const RawMouse& mouse = g_client.get< MouseReads >( ).mouse( );
			if( !mouse.divider_installed( ) ) {
				console_print( "[p2sr] viewsnap: divide: no count divider here\n" );
				return;
			}

			// a copy, so the game's own divider doesn't move.
			CountDivider divider = mouse.count_divider( );

			// the view turns as in the game, a read at a time.
			const snap_step_t& step = snaps.*g_step;
			const view_t       from{ clamp_pitch( step.m_from_pitch ), wrap_yaw( step.m_from_yaw ) };
			view_t             view = from;
			std::string        raw;
			int                game_x{ };
			int                game_y{ };

			for( int at = 2; at + 1 < command.ArgC( ); at += 2 ) {
				int x = std::atoi( command.Arg( at ) );
				int y = std::atoi( command.Arg( at + 1 ) );
				raw += " " + std::to_string( x ) + " " + std::to_string( y );

				divider.apply( x, y );
				view = apply_counts( view, snaps.*g_values, x, y );
				game_x += x;
				game_y += y;
			}

			console_print( "[p2sr] viewsnap: divide raw%s game %d %d\n", raw.c_str( ), game_x, game_y );
			if( !snaps.armed( ) )
				return;

			// where should the armed step land? a locked axis stays where it starts.
			const view_t turn = step_turn( step );
			const view_t target{ clamp_pitch( from.m_pitch + turn.m_pitch ), wrap_yaw( from.m_yaw + turn.m_yaw ) };
			const bool   lands = std::fabs( view.m_pitch - target.m_pitch ) < 0.001f &&
			                   std::fabs( wrap_yaw( view.m_yaw - target.m_yaw ) ) < 0.001f;

			// a turn or set sensitivity step has no target to miss.
			const char* const verdict = lands || !kind_locks( step.m_kind ) ? "lands" : "misses";

			console_print( "[p2sr] viewsnap: view %.4f %.4f target %.4f %.4f %s (%.9g %.9g)\n", view.m_pitch, view.m_yaw,
			               target.m_pitch, target.m_yaw, verdict, view.m_pitch, view.m_yaw );
		}

		// p2sr_test_snap status|divide (tests/game/viewsnaps.cfg).
		void test_snap_command( const sdk::CCommand& command ) {
			const Viewsnaps& snaps = g_client.get< Viewsnaps >( );

			if( argument_is( command, 1, "status" ) )
				print_status( snaps );
			else if( argument_is( command, 1, "divide" ) )
				print_divided( snaps, command );
			else
				console_print( "[p2sr] usage: p2sr_test_snap status|divide <x> <y> [<x> <y> ...]\n" );
		}
	}

	ViewsnapCommands::ViewsnapCommands( ) : SelfAdding{ "viewsnap_commands", stage_t::mods } {
	}

	void ViewsnapCommands::first_frame( ) {
		if( !client( ).test_mode( ) )
			return;

		game( ).add_command( "p2sr_test_snap",
		                     "How a viewsnap sets the mouse (test mode only): p2sr_test_snap status|divide <x> <y> ...",
		                     &test_snap_command );
	}
}

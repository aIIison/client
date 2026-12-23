#include "hud_part.h"

#include "boards/demo_watch.h"
#include "boards/playback.h"
#include "challenge_mode/cm_finish_screen.h"
#include "challenge_mode/cm_screen.h"
#include "console.h"
#include "console/console.h"
#include "coop/chat.h"
#include "coop/coop_lobby_screen.h"
#include "coop/host_swap.h"
#include "custom_actions/custom_actions.h"
#include "demos/demo_start.h"
#include "demos/demos_screen.h"
#include "fullgame/fullgame_screen.h"
#include "game_options/game_options_screen.h"
#include "game_part.h"
#include "import/livesplit_import.h"
#include "import/sar_import_screen.h"
#include "leaderboard.h"
#include "loading/boot_screen.h"
#include "loading/loading_screen.h"
#include "menus/menu_screen.h"
#include "menus/pause_screen.h"
#include "mod_loader.h"
#include "modpacks/modpacks_page.h"
#include "practice/practice.h"
#include "practice/practice_screen.h"
#include "run/preflight_screen.h"
#include "settings/session_panel.h"
#include "settings/settings_model.h"
#include "text.h"
#include "triggers/trigger_tools.h"
#include "ui.h"
#include "ui_backend.h"
#include "update_check/update_check.h"
#include "viewsnaps/viewsnaps.h"
#include "viewsnaps/viewsnaps_panel.h"

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>

namespace p2sr {

	namespace {
		// p2sr_hud_edit [done|cancel|drag x y to_x to_y [free]]: open the HUD
		// layout editor, close the open one keeping or dropping its changes,
		// or drag in it the way the mouse does (screen pixels; free is Alt),
		// or edit another layout (cm, fullgame, practice), switch Edit all
		// layouts or Copy to all layouts, for the game tests
		// (tests/game/hud_editor.cfg, hud_all_layouts.cfg). then its state and
		// every element it measured.
		void P2SR_CDECL hud_edit_command( const sdk::CCommand& command ) {
			hud::HudEditor&  editor = g_client.hud( ).m_hud_editor;
			const char*      action = command.ArgC( ) > 1 ? command.Arg( 1 ) : "";
			std::int32_t     point[ 4 ]{ };
			hud::layout_id_t picked{ };
			if( std::strcmp( action, "done" ) == 0 )
				editor.done( );
			else if( std::strcmp( action, "cancel" ) == 0 )
				editor.cancel( );
			else if( std::strcmp( action, "drag" ) == 0 ) {
				const bool free  = command.ArgC( ) == 7 && std::strcmp( command.Arg( 6 ), "free" ) == 0;
				bool       valid = editor.showing( ) && ( command.ArgC( ) == 6 || free );
				for( int index = 0; index < 4; ++index )
					valid = valid && parse_whole( command.Arg( 2 + index ), point[ index ] ) && point[ index ] >= 0;
				if( !valid ) {
					console_print(
					    "[p2sr] usage: p2sr_hud_edit drag <x> <y> <to x> <to y> [free], with the editor open\n" );
					return;
				}
				editor.press( static_cast< float >( point[ 0 ] ), static_cast< float >( point[ 1 ] ) );
				editor.move( static_cast< float >( point[ 2 ] ), static_cast< float >( point[ 3 ] ), free );
				editor.release( static_cast< float >( point[ 2 ] ), static_cast< float >( point[ 3 ] ), free );
			} else if( std::strcmp( action, "layout" ) == 0 && command.ArgC( ) == 3 &&
			           hud::layout_named( command.Arg( 2 ), picked ) )
				editor.pick_layout( picked );
			else if( std::strcmp( action, "all" ) == 0 && command.ArgC( ) == 3 &&
			         ( std::strcmp( command.Arg( 2 ), "on" ) == 0 || std::strcmp( command.Arg( 2 ), "off" ) == 0 ) )
				editor.set_all_layouts( std::strcmp( command.Arg( 2 ), "on" ) == 0 );
			else if( std::strcmp( action, "copy" ) == 0 )
				editor.copy_to_all( );
			else if( action[ 0 ] ) {
				console_print( "[p2sr] usage: p2sr_hud_edit [done|cancel|drag <x> <y> <to x> <to y> [free]|layout "
				               "<cm|fullgame|practice>|all <on|off>|copy]\n" );
				return;
			} else if( !g_client.hud( ).open_hud_editor( ) )
				console_print( "[p2sr] the HUD layout editor isn't available: see p2sr_status\n" );

			console_print( "[p2sr] hud editor: %s, %u elements, screen %.0fx%.0f, editing %s%s, in use %s\n",
			               editor.showing( ) ? "open" : "closed",
			               static_cast< unsigned >( g_client.hud( ).m_hud.registry( ).count( ) ),
			               editor.screen_width( ), editor.screen_height( ), hud::layout_name( editor.layout( ) ),
			               editor.all_layouts( ) ? " (all layouts)" : "",
			               hud::layout_name( g_client.hud( ).m_hud.layout( ) ) );
			for( std::size_t at = 0; editor.showing( ) && at < editor.item_count( ); ++at ) {
				const hud::editor_item_t& item   = editor.items( )[ at ];
				const auto                index  = static_cast< std::size_t >( item.m_index );
				const hud::layout_t       layout = g_client.hud( ).m_hud.registry( ).layout( index );
				console_print( "[p2sr]   %s: %s at %.0f,%.0f %.0fx%.0f, %s %+.4f %+.4f%s\n",
				               g_client.hud( ).m_hud.registry( ).element( index )->m_id.c_str( ),
				               item.m_measured ? "measured" : "not measured", item.m_left, item.m_top, item.m_width,
				               item.m_height, hud::anchor_name( layout.m_anchor ), layout.m_x, layout.m_y,
				               item.m_shown ? "" : ", hidden" );
			}
		}

		// p2sr_hud_layout: the HUD layout the mode uses, the one shown, and
		// whether each element shows in it, for the game test
		// (tests/game/hud_layouts.cfg).
		void P2SR_CDECL hud_layout_command( const sdk::CCommand& ) {
			const hud::HudRegistry& registry = g_client.hud( ).m_hud.registry( );
			std::string             elements;
			for( std::size_t index = 0; index < registry.count( ); ++index )
				elements += ( index ? ", " : "" ) + registry.element( index )->m_id +
				            ( registry.visible( index ) ? " shown" : " hidden" );
			console_print( "[p2sr] hud layout: %s (showing %s%s): %s\n",
			               hud::layout_name( g_client.hud( ).m_hud.layout( ) ),
			               hud::layout_name( registry.selected( ) ), registry.switching( ) ? ", switching" : "",
			               elements.empty( ) ? "no elements" : elements.c_str( ) );
		}

		// p2sr_hud_splits: the HUD's splits panel in a line, for the game
		// tests (tests/game/trigger_view.cfg).
		void P2SR_CDECL hud_splits_command( const sdk::CCommand& ) {
			char line[ 512 ];
			g_client.hud( ).m_hud.format_splits( line, sizeof( line ) );
			console_print( "[p2sr] hud splits: %s\n", line[ 0 ] ? line : "none" );
		}

		// p2sr_hud_values: the HUD's timer, speed and lit keys in a line, then
		// the performance overlay's frame rate and latencies and the
		// position element's axes, for the game tests
		// (tests/game/coop_guest_hud.cfg, #428; hud_latency.cfg; position_eye.cfg).
		void P2SR_CDECL hud_values_command( const sdk::CCommand& ) {
			const hud::Hud&         hud         = g_client.hud( ).m_hud;
			const hud::Performance& performance = hud.performance( );
			char                    keys[ hud::Hud::key_count + 1 ]{ };
			for( std::size_t index = 0; index < hud::Hud::key_count; ++index )
				keys[ index ] = hud.key( index ) ? "FLBRJDPS"[ index ] : '-';
			console_print(
			    "[p2sr] hud values: shown %d, time %s, delta %s, %s, speed %d, keys %s; performance fps %s, input "
			    "to %s %s ms, 1%% high %s ms, render %s ms; position %s %s %s\n",
			    hud.visible( ) ? 1 : 0, hud.time_text( ), hud.delta_text( )[ 0 ] ? hud.delta_text( ) : "none",
			    hud.comparison_text( )[ 0 ] ? hud.comparison_text( ) : "no comparison", hud.speed( ), keys,
			    performance.text( hud::perf_value_t::fps ), performance.row( ).m_to_screen ? "screen" : "present",
			    performance.text( hud::perf_value_t::delay ), performance.text( hud::perf_value_t::delay_high ),
			    performance.row( ).m_render_known ? performance.text( hud::perf_value_t::render ) : "none",
			    hud.readout_text( 0, 0 ), hud.readout_text( 0, 1 ), hud.readout_text( 0, 2 ) );
		}
	}

	void HudPart::add_commands( ) {
		EngineBridge& engine = m_client->game( ).m_engine;

		engine.add_command(
		    "p2sr_hud_edit",
		    "Open the HUD layout editor, close it, drag in it or edit another layout: p2sr_hud_edit [done|cancel|drag "
		    "<x> <y> <to x> <to y> [free]|layout <cm|fullgame|practice>|all <on|off>|copy].",
		    &hud_edit_command );

		engine.add_command( "p2sr_hud_layout", "Print the HUD layout in use and which elements it shows.",
		                    &hud_layout_command );

		engine.add_command( "p2sr_hud_splits",
		                    "Print the HUD's splits panel: each split, x when reached, * on the next.",
		                    &hud_splits_command );

		engine.add_command(
		    "p2sr_hud_values",
		    "Print what the HUD shows: shown, time, delta, comparison, speed, the lit keys, the performance overlay's "
		    "numbers and the position.",
		    &hud_values_command );
	}
}

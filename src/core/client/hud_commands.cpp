#include "hud_part.h"

#include "boards/playback.h"
#include "console.h"
#include "game_part.h"
#include "hud/hud_inputs.h"
#include "hud/hud_performance.h"
#include "hud/hud_position.h"
#include "hud/hud_speed.h"
#include "hud/hud_timer.h"
#include "text.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

// the HUD's console commands, for development and the game tests.
namespace p2sr {

	namespace {
		// -- the layout editor --

		// a drag as the mouse does it, in screen pixels.
		struct drag_t {
			std::int32_t m_points[ 4 ];  // from x and y, to x and y
			bool         m_free;         // Alt is down: nothing snaps
		};

		// drag <x> <y> <to x> <to y> [free]; false for anything else.
		bool read_drag( const sdk::CCommand& command, drag_t& drag ) {
			const std::string_view last = command.Arg( 6 );
			drag.m_free                 = command.ArgC( ) == 7 && last == "free";

			if( command.ArgC( ) != 6 && !drag.m_free )
				return false;

			// four places on the screen.
			for( int index = 0; index < 4; ++index ) {
				std::int32_t& point = drag.m_points[ index ];

				if( !parse_whole( command.Arg( 2 + index ), point ) || point < 0 )
					return false;
			}

			return true;
		}

		bool drag_in_editor( hud::HudEditor& editor, const sdk::CCommand& command ) {
			// is there an editor to drag in, and a drag to make?
			drag_t drag{ };

			if( !editor.showing( ) || !read_drag( command, drag ) ) {
				console_print(
				    "[p2sr] usage: p2sr_hud_edit drag <x> <y> <to x> <to y> [free], with the editor open\n" );

				return false;
			}

			// where it starts and ends.
			const auto from_x = static_cast< float >( drag.m_points[ 0 ] );
			const auto from_y = static_cast< float >( drag.m_points[ 1 ] );
			const auto to_x   = static_cast< float >( drag.m_points[ 2 ] );
			const auto to_y   = static_cast< float >( drag.m_points[ 3 ] );

			// the mouse goes down, moves and lets go.
			editor.press( from_x, from_y );
			editor.move( to_x, to_y, drag.m_free );
			editor.release( to_x, to_y, drag.m_free );

			return true;
		}

		// false when the words make no sense, which it says.
		bool act_on_editor( hud::HudEditor& editor, const sdk::CCommand& command ) {
			const std::string_view action = command.Arg( 1 );
			const std::string_view value  = command.Arg( 2 );
			const bool             pair   = command.ArgC( ) == 3;
			const bool             on     = value == "on";

			// no action opens it.
			if( action.empty( ) ) {
				if( !g_client.hud( ).open_hud_editor( ) )
					console_print( "[p2sr] the HUD layout editor isn't available: see p2sr_status\n" );

				return true;
			}

			if( action == "drag" )
				return drag_in_editor( editor, command );

			// close it, keeping or dropping its changes.
			if( action == "done" ) {
				editor.done( );
				return true;
			}

			if( action == "cancel" ) {
				editor.cancel( );
				return true;
			}

			// edit another layout, or all of them.
			hud::layout_id_t layout{ };

			if( action == "layout" && pair && hud::layout_named( command.Arg( 2 ), layout ) ) {
				editor.pick_layout( layout );
				return true;
			}

			const bool switched = on || value == "off";

			if( action == "all" && pair && switched ) {
				editor.set_all_layouts( on );
				return true;
			}

			if( action == "copy" ) {
				editor.copy_to_all( );
				return true;
			}

			console_print( "[p2sr] usage: p2sr_hud_edit [done|cancel|drag <x> <y> <to x> <to y> [free]|layout "
			               "<cm|fullgame|practice>|all <on|off>|copy]\n" );

			return false;
		}

		void print_editor_item( const hud::editor_item_t& item ) {
			const hud::HudRegistry& registry = g_client.hud( ).m_hud.registry( );
			const auto              index    = static_cast< std::size_t >( item.m_index );
			const hud::layout_t     layout   = registry.layout( index );

			console_print( "[p2sr]   %s: %s at %.0f,%.0f %.0fx%.0f, %s %+.4f %+.4f%s\n",
			               registry.element( index )->m_id.c_str( ), item.m_measured ? "measured" : "not measured",
			               item.m_left, item.m_top, item.m_width, item.m_height, hud::anchor_name( layout.m_anchor ),
			               layout.m_x, layout.m_y, item.m_shown ? "" : ", hidden" );
		}

		// p2sr_hud_edit [action]: opens the layout editor or acts in the open one, then prints its state
		// and every element (tests/game/hud_editor.cfg, hud_all_layouts.cfg).
		void hud_edit_command( const sdk::CCommand& command ) {
			hud::Hud&       hud    = g_client.hud( ).m_hud;
			hud::HudEditor& editor = g_client.hud( ).m_hud_editor;

			if( !act_on_editor( editor, command ) )
				return;

			console_print( "[p2sr] hud editor: %s, %u elements, screen %.0fx%.0f, editing %s%s, in use %s\n",
			               editor.showing( ) ? "open" : "closed", static_cast< unsigned >( hud.registry( ).count( ) ),
			               editor.screen_width( ), editor.screen_height( ), hud::layout_name( editor.layout( ) ),
			               editor.all_layouts( ) ? " (all layouts)" : "", hud::layout_name( hud.layout( ) ) );

			// a closed editor measured nothing.
			if( !editor.showing( ) )
				return;

			for( std::size_t index = 0; index < editor.item_count( ); ++index )
				print_editor_item( editor.items( )[ index ] );
		}

		// -- what the HUD shows --

		// what the layout does with an element; held: it has it, but there is nothing for the element to show.
		const char* element_state( const hud::HudRegistry& registry, std::size_t index ) {
			if( !registry.visible( index ) )
				return "hidden";

			return registry.drawn( index ) ? "shown" : "held";
		}

		// p2sr_hud_layout: the layout the mode uses, the one shown, and each element in it
		// (tests/game/hud_layouts.cfg).
		void hud_layout_command( const sdk::CCommand& ) {
			hud::Hud&               hud      = g_client.hud( ).m_hud;
			const hud::HudRegistry& registry = hud.registry( );

			// "id shown", "id held" or "id hidden" for each element, with commas between.
			std::string elements;

			for( std::size_t index = 0; index < registry.count( ); ++index ) {
				if( index > 0 )
					elements += ", ";

				elements += registry.element( index )->m_id;
				elements += " ";
				elements += element_state( registry, index );
			}

			console_print( "[p2sr] hud layout: %s (showing %s%s): %s\n", hud::layout_name( hud.layout( ) ),
			               hud::layout_name( registry.selected( ) ), registry.switching( ) ? ", switching" : "",
			               elements.empty( ) ? "no elements" : elements.c_str( ) );
		}

		// p2sr_hud_splits: the splits panel in a line (tests/game/trigger_view.cfg).
		void hud_splits_command( const sdk::CCommand& ) {
			char line[ 512 ];
			g_client.get< hud::TimerElement >( ).format_splits( line, sizeof( line ) );

			console_print( "[p2sr] hud splits: %s\n", line[ 0 ] ? line : "none" );
		}

		// p2sr_hud_values: the timer, speed, held keys, performance overlay and position in a line. an element that is
		// hidden says what it showed last
		// (tests/game/coop_guest_hud.cfg, hud_latency.cfg, position_eye.cfg).
		void hud_values_command( const sdk::CCommand& ) {
			const hud::Hud&             hud         = g_client.hud( ).m_hud;
			const hud::TimerElement&    timer       = g_client.get< hud::TimerElement >( );
			const hud::PositionElement& position    = g_client.get< hud::PositionElement >( );
			const hud::Performance&     performance = g_client.get< hud::PerformanceElement >( ).values( );

			// a letter for each key held.
			char keys[ hud::key_count + 1 ]{ };

			for( std::size_t index = 0; index < hud::key_count; ++index )
				keys[ index ] = hud::pressed( hud.player( ), index ) ? "FLBRJDPSU"[ index ] : '-';

			// the texts that can be empty.
			const char* delta      = timer.delta_text( )[ 0 ] ? timer.delta_text( ) : "none";
			const char* comparison = timer.comparison_text( )[ 0 ] ? timer.comparison_text( ) : "nothing";
			const char* render     = performance.row( ).m_render_known ? performance.text( hud::perf_value_t::render )
			                                                           : "none";

			console_print(
			    "[p2sr] hud values: shown %d, time %s, delta %s, vs %s %s, speed %d, keys %s; performance fps %s, input "
			    "to %s %s ms, 1%% high %s ms, render %s ms; position %s %s %s\n",
			    hud.visible( ) ? 1 : 0, timer.time_text( ), delta, comparison, timer.comparison_time_text( ),
			    static_cast< int >( hud::speed_of( hud.player( ).m_velocity ).m_total ), keys,
			    performance.text( hud::perf_value_t::fps ), performance.row( ).m_to_screen ? "screen" : "present",
			    performance.text( hud::perf_value_t::delay ), performance.text( hud::perf_value_t::delay_high ), render,
			    position.text( 0 ), position.text( 1 ), position.text( 2 ) );
		}
	}

	void HudPart::add_commands( ) {
		EngineBridge& engine = m_client->game( ).m_engine;

		engine.add_word_command( "p2sr_hud_edit",
		                         "Open the HUD layout editor, close it, drag in it or edit another layout",
		                         "done|cancel|drag <x> <y> <to x> <to y> [free]|layout <cm|fullgame|practice>|"
		                         "all <on|off>|copy",
		                         &hud_edit_command );

		engine.add_command( "p2sr_hud_layout", "Print the HUD layout in use and which elements it shows.",
		                    &hud_layout_command );

		engine.add_command( "p2sr_hud_splits",
		                    "Print the HUD's splits panel: each split, x when reached, * on the next.",
		                    &hud_splits_command );

		engine.add_command(
		    "p2sr_hud_values",
		    "Print what the HUD shows: shown, time, delta, comparison, speed, the held keys, the performance overlay's "
		    "numbers and the position.",
		    &hud_values_command );
	}
}

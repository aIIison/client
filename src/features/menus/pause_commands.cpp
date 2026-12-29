#include "bridge/engine_bridge.h"
#include "challenge_mode/cm_model.h"
#include "client.h"
#include "console.h"
#include "game_state.h"
#include "pause_screen.h"
#include "pause_takeover.h"
#include "screen_input.h"

#include <cstdint>
#include <string_view>

// p2sr_pause: the pause menu's state, and its entries from the console, for development and the game tests.
namespace p2sr::pause {
	namespace {
		// takes Select chamber, picks the map in its list and loads it, as a click on each would.
		void select_chamber( PauseScreen& screen, const char* map ) {
			screen.activate( entry_t::select_chamber );

			// no list opens where the entry can't act, or where it goes back to the Practice screen.
			if( !screen.picking( ) ) {
				console_print( "[p2sr] pause menu: no chamber list: %s\n", screen.view( ).m_select_note );
				return;
			}

			// is the map in the list?
			const auto chapter = static_cast< std::int32_t >( cm::chapter_of( map ) );
			const bool listed  = screen.show_chapter( chapter ) && screen.pick_chamber( cm::map_index( map ) );

			console_print( "[p2sr] pause menu: select chamber %s, list %s, %u chambers\n", map,
			               listed ? "picked it" : "doesn't hold it",
			               static_cast< unsigned >( screen.chamber_count( ) ) );

			// load it, or close the list again.
			if( listed )
				screen.load_chamber( );
			else
				screen.key( ui_key::escape );
		}

		// chooses the open menu's entry of that name.
		void choose_pause_entry( PauseScreen& screen, std::string_view name ) {
			struct entry_name_t {
				const char* m_name;
				entry_t     m_entry;
			};

			constexpr entry_name_t entries[]{
			    { "resume", entry_t::resume },
			    { "restart", entry_t::restart },
			    { "settings", entry_t::settings },
			    { "exit", entry_t::exit_to_menu },
			    { "quit", entry_t::quit },
			    { "hud_layout", entry_t::hud_layout },
			    { "hub", entry_t::go_to_hub },
			};

			for( const entry_name_t& entry : entries ) {
				if( name == entry.m_name )
					screen.activate( entry.m_entry );
			}
		}

		// p2sr_pause [entry]: chooses an entry of the open pause menu, then prints its state. mode flips
		// its Run/Practice switch as Tab does (tests/game/pause.cfg, pause_select_chamber.cfg).
		void pause_command( const sdk::CCommand& command ) {
			auto&                  screen   = g_client.get< PauseScreen >( );
			const auto&            takeover = g_client.get< PauseTakeover >( );
			const std::string_view name     = command.Arg( 1 );

			// an entry needs the menu open.
			if( screen.showing( ) ) {
				if( name == "mode" )
					screen.key( ui_key::tab );
				else if( name == "chamber" && command.ArgC( ) > 2 )
					select_chamber( screen, command.Arg( 2 ) );
				else
					choose_pause_entry( screen, name );
			}

			console_print( "[p2sr] pause menu: %s, game %s, game ui %s, takeover %s\n",
			               screen.showing( ) ? "open" : "closed",
			               g_client.game_state( ).m_paused ? "paused" : "running",
			               takeover.game_ui_visible( ) ? "up" : "down",
			               takeover.hooked( ) ? "hooked" : "not hooked" );
		}
	}

	void PauseScreen::first_frame( ) {
		game( ).add_word_command( "p2sr_pause", "Show the pause menu's state, or choose an entry of the open one",
		                          "resume|restart|settings|exit|quit|hud_layout|hub|mode|chamber <map>", &pause_command );
	}
}

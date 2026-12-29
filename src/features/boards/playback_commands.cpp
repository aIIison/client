#include "playback.h"

#include "bridge/engine_bridge.h"
#include "client.h"
#include "client/command_arguments.h"
#include "client/hud_part.h"
#include "console.h"

// the playback controls from the console.
namespace p2sr::boards {
	namespace {
		// what the controls show, with the game's tick.
		void print_playback( const PlaybackControls& playback ) {
			const game_state_t& state = g_client.game_state( );

			// the controls.
			const char* controls = playback.showing( ) ? "showing" : "hidden";
			const char* seek_bar = playback.length_known( ) ? "shown" : "hidden";
			const char* ui       = playback.clean( ) ? "hidden" : "shown";
			const char* bar      = playback.bar_hidden( ) ? "hidden" : "shown";
			const char* paused   = playback.paused( ) ? "paused" : "playing";
			const char* question = playback.asking( ) ? "open" : "closed";

			// where they are.
			const int  position = static_cast< int >( playback.position( ) );
			const int  length   = static_cast< int >( playback.length( ) );
			const auto lift     = static_cast< double >( g_client.hud( ).m_hud.registry( ).lift( ) );

			// the game.
			const int   tick    = static_cast< int >( state.m_tick );
			const char* demo    = state.m_demo_playback ? "plays" : "stopped";
			const char* loading = state.m_loading ? "yes" : "no";

			console_print( "[p2sr] playback: %s, position %d of %d ticks, seek bar %s, UI %s, bar %s, HUD lift "
			               "%.2f; game tick %d, demo %s, loading %s; %s, leave question %s\n",
			               controls, position, length, seek_bar, ui, bar, lift, tick, demo, loading, paused, question );
		}

		// p2sr_playback state, or <control> [value] (tests/game/demo_menu.cfg, cm_finish_watch.cfg).
		void playback_command( const sdk::CCommand& command ) {
			PlaybackControls& playback = g_client.get< PlaybackControls >( );

			// only asked how they are?
			if( argument_is( command, 1, "state" ) ) {
				print_playback( playback );
				return;
			}

			// press one.
			const char* control = command.Arg( 1 );
			const char* value   = command.Arg( 2 );

			if( !playback.command( control, value ) ) {
				console_print( "[p2sr] playback: %s %s didn't run\n", control, value );
				return;
			}

			// where it went: a seek lands on an aligned tick.
			console_print( "[p2sr] playback: %s %s, at %d\n", control, value,
			               static_cast< int >( playback.position( ) ) );
		}
	}

	void PlaybackControls::first_frame( ) {
		game( ).add_word_command( "p2sr_playback", "Use the demo playback controls",
		                          "pause|seek <ticks>|seek_to <tick>|step|restart|speed <0-4>|side|hide|bar|previous|"
		                          "next|demo <index>|maps|stop|esc|enter|state",
		                          &playback_command );
	}
}

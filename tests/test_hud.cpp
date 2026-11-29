#include "tests.h"

#include "config.h"
#include "events.h"
#include "game_state.h"
#include "hud/hud.h"
#include "ui.h"

#include <cstdint>

namespace p2sr::tests {
	namespace {
		// a press lit for at least the hold, a long one exactly as long as
		// held, and hold 0 exactly as the commands say.
		bool test_hold_key( ) {
			hud::key_hold_t key{ };
			const bool      one_tick = hud::hold_key( key, true, 0.0, 0.1 ) && hud::hold_key( key, false, 0.016, 0.1 ) && hud::hold_key( key, false, 0.099, 0.1 ) &&
			                      !hud::hold_key( key, false, 0.1, 0.1 );

			// held for 0.5 s: lit until released, not one hold past it.
			key                   = { };
			const bool long_press = hud::hold_key( key, true, 1.0, 0.1 ) && hud::hold_key( key, true, 1.5, 0.1 ) && !hud::hold_key( key, false, 1.516, 0.1 );

			// a second press restarts the hold.
			key              = { };
			const bool again = hud::hold_key( key, true, 2.0, 0.1 ) && hud::hold_key( key, false, 2.05, 0.1 ) && hud::hold_key( key, true, 2.08, 0.1 ) &&
			                   hud::hold_key( key, false, 2.17, 0.1 ) && !hud::hold_key( key, false, 2.181, 0.1 );

			key              = { };
			const bool exact = hud::hold_key( key, true, 3.0, 0.0 ) && !hud::hold_key( key, false, 3.016, 0.0 );

			return one_tick && long_press && again && exact;
		}

		struct inputs_rig_t {
			Events       m_events;
			Config       m_config;
			Ui           m_ui;
			hud::Hud     m_hud;
			game_state_t m_state{ };

			~inputs_rig_t( ) {
				m_hud.remove( );
			}

			bool start( ) {
				hud::hud_sources_t sources{ };
				sources.m_ui     = &m_ui;
				sources.m_config = &m_config;
				sources.m_events = &m_events;
				if( !m_hud.install( sources ) )
					return false;

				m_state.m_map[ 0 ]          = 'x';
				m_state.m_player.m_known    = true;
				m_state.m_interval_per_tick = 1.0f / 60.0f;
				return true;
			}

			// one frame at 60 fps; jump in this frame's commands only.
			bool frame( bool jump ) {
				m_state.m_player.m_buttons_seen = jump ? button_jump : 0u;
				m_events.dispatch( frame_event_t{ 0, 1.0f / 60.0f, &m_state } );
				return m_hud.key( hud::Hud::key_jump );
			}
		};

		// the frames a one-command press stays lit, the press frame included.
		int lit_frames( inputs_rig_t& rig ) {
			if( !rig.frame( true ) )
				return 0;
			int frames = 1;
			while( frames < 100 && rig.frame( false ) )
				++frames;
			return frames;
		}

		// a jump in one command between two frames (a scroll-wheel jump, or
		// `+jump; wait; -jump`) while m_buttons, the last command, never has
		// it: lit for the default 100 ms, six frames at 60 fps (a seventh
		// when float rounding lands on the boundary), then off.
		bool test_one_command_jump( ) {
			inputs_rig_t rig;
			if( !rig.start( ) )
				return false;
			const setting_id_t hold = rig.m_config.find( "hud_inputs_hold" );
			if( hold == invalid_setting || rig.m_config.integer( hold ) != hud::default_input_hold_ms )
				return false;
			const int by_default = lit_frames( rig );

			// 0: exactly the frame whose commands had it.
			if( !rig.m_config.set_integer( hold, 0 ) )
				return false;
			const int exact = lit_frames( rig );

			// 250 ms: fifteen frames.
			if( !rig.m_config.set_integer( hold, 250 ) )
				return false;
			const int longer = lit_frames( rig );

			return by_default >= 6 && by_default <= 7 && exact == 1 && longer >= 15 && longer <= 16;
		}

		// held keys show as before, from m_buttons alone (a state without
		// m_buttons_seen), and the hold never lights a key nobody pressed.
		bool test_held_keys( ) {
			inputs_rig_t rig;
			if( !rig.start( ) )
				return false;

			rig.m_state.m_player.m_buttons = button_forward | button_duck;
			rig.frame( false );
			const bool held = rig.m_hud.key( 0 ) && rig.m_hud.key( 5 ) && !rig.m_hud.key( 1 ) && !rig.m_hud.key( hud::Hud::key_jump );

			// released after ten frames: off once the hold from the press start is over.
			for( int frame = 0; frame < 10; ++frame )
				rig.frame( false );
			rig.m_state.m_player.m_buttons = 0;
			rig.frame( false );
			return held && !rig.m_hud.key( 0 ) && !rig.m_hud.key( 5 );
		}

		constexpr test_t tests[]{
		    { "hold_key", test_hold_key },
		    { "one_command_jump", test_one_command_jump },
		    { "held_keys", test_held_keys },
		};
	}

	test_table_t hud_tests( ) noexcept {
		return make_table( tests );
	}
}

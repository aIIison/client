#include "hud/hud_speed.h"
#include "hud_test_support.h"
#include "tests.h"

#include <cstdint>

// what every element of its own gets from HudElement, on the speed's example.
namespace p2sr::tests {
	namespace {
		// in a level, with the speed shown.
		bool show_speed( editor_rig_t& rig ) {
			if( !rig.start( ) )
				return false;

			rig.m_state.m_map[ 0 ]       = 'x';
			rig.m_state.m_player.m_known = true;
			rig.m_hud.registry( ).set_visible( rig.find( "speed" ), true );
			rig.frame( );

			return true;
		}

		// hidden, nothing is pushed; shown, only what changed.
		bool test_element_pushes( ) {
			editor_rig_t rig;
			if( !rig.start( ) )
				return false;

			rig.m_state.m_map[ 0 ]          = 'x';
			rig.m_state.m_player.m_known    = true;
			rig.m_state.m_player.m_velocity = { 300.0f, 0.0f, 0.0f };
			rig.frame( );
			const bool hidden = rig.m_speed.pushes( ) == 0;

			rig.m_hud.registry( ).set_visible( rig.find( "speed" ), true );
			rig.frame( );
			const std::uint64_t shown = rig.m_speed.pushes( );

			rig.frame( );
			const bool still = rig.m_speed.pushes( ) == shown;

			// falling as fast as it runs: the speed, the vertical one with its width, and the meter.
			rig.m_state.m_player.m_velocity = { 300.0f, 0.0f, -300.0f };
			rig.frame( );
			const bool moved = rig.m_speed.pushes( ) == shown + 4;

			return hidden && shown > 0 && still && moved;
		}

		// an option of the player's reaches the document as one value, at the next frame.
		bool test_element_option( ) {
			editor_rig_t rig;
			if( !show_speed( rig ) )
				return false;

			hud::HudRegistry&   registry = rig.m_hud.registry( );
			const std::size_t   speed    = rig.find( "speed" );
			const std::uint64_t before   = rig.m_speed.pushes( );

			const bool set = registry.set_value( speed, registry.options( speed ).find( "meter" ), 0 );
			rig.frame( );

			return set && rig.m_speed.pushes( ) == before + 1;
		}

		// gone from the HUD, it gets no frame and its place is free.
		bool test_element_leaves( ) {
			editor_rig_t rig;
			if( !show_speed( rig ) )
				return false;

			const std::size_t count = rig.m_hud.registry( ).count( );
			rig.m_speed.remove( );
			rig.frame( );

			return rig.m_hud.registry( ).count( ) == count - 1 && rig.m_speed.join( rig.m_ui, rig.m_hud );
		}

		constexpr test_t tests[]{
		    { "hud element pushes what changed", test_element_pushes },
		    { "hud element option", test_element_option },
		    { "hud element leaves", test_element_leaves },
		};
	}

	const add_tests_t add{ tests };
}

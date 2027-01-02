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
			const bool hidden = rig.pushes_of< hud::SpeedElement >( ) == 0;

			rig.m_hud.registry( ).set_visible( rig.find( "speed" ), true );
			rig.frame( );
			const std::uint64_t shown = rig.pushes_of< hud::SpeedElement >( );

			rig.frame( );
			const bool still = rig.pushes_of< hud::SpeedElement >( ) == shown;

			// falling as fast as it runs: the speed, the vertical one with its width and room, and the meter.
			rig.m_state.m_player.m_velocity = { 300.0f, 0.0f, -300.0f };
			rig.frame( );
			const bool moved = rig.pushes_of< hud::SpeedElement >( ) == shown + 5;

			return hidden && shown > 0 && still && moved;
		}

		// what the document gets in some frames at a speed.
		std::uint64_t pushes_at( editor_rig_t& rig, float velocity, int frames ) {
			const std::uint64_t before = rig.pushes_of< hud::SpeedElement >( );

			rig.m_state.m_player.m_velocity = { velocity, 0.0f, 0.0f };

			for( int frame = 0; frame < frames; ++frame )
				rig.frame( );

			return rig.pushes_of< hud::SpeedElement >( ) - before;
		}

		// a number's room tweens from the frame its text changes in, a shorter one's as well as a longer one's, and then
		// stays.
		bool test_element_widths( ) {
			constexpr int whole_tween{ 60 };
			editor_rig_t  rig;
			if( !show_speed( rig ) )
				return false;

			pushes_at( rig, 120.0f, whole_tween );
			const bool same = pushes_at( rig, 110.0f, 1 ) > 0 && pushes_at( rig, 110.0f, whole_tween ) == 0;

			const bool narrower = pushes_at( rig, 95.0f, 1 ) > 0 && pushes_at( rig, 95.0f, 1 ) > 0 &&
			                      pushes_at( rig, 95.0f, whole_tween ) > 2 && pushes_at( rig, 95.0f, 1 ) == 0;

			const bool wider = pushes_at( rig, 110.0f, 1 ) > 0 && pushes_at( rig, 110.0f, 1 ) > 0 &&
			                   pushes_at( rig, 110.0f, whole_tween ) > 2 && pushes_at( rig, 110.0f, 1 ) == 0;

			return same && narrower && wider;
		}

		// an option of the player's reaches the document as one value, at the next frame.
		bool test_element_option( ) {
			editor_rig_t rig;
			if( !show_speed( rig ) )
				return false;

			hud::HudRegistry&   registry = rig.m_hud.registry( );
			const std::size_t   index    = rig.find( "speed" );
			const std::uint64_t before   = rig.pushes_of< hud::SpeedElement >( );

			const bool set = registry.set_value( index, registry.options( index ).find( "meter" ), 0 );
			rig.frame( );

			return set && rig.pushes_of< hud::SpeedElement >( ) == before + 1;
		}

		// gone from the HUD, it gets no frame and its place is free.
		bool test_element_leaves( ) {
			editor_rig_t rig;
			if( !show_speed( rig ) )
				return false;

			const std::size_t count = rig.m_hud.registry( ).count( );
			auto&             speed = rig.get< hud::SpeedElement >( );
			speed.remove( );
			rig.frame( );
			const bool gone = rig.m_hud.registry( ).count( ) == count - 1;

			speed.install( );

			return gone && rig.m_hud.registry( ).count( ) == count;
		}

		constexpr test_t tests[]{
		    { "hud element pushes what changed", test_element_pushes },
		    { "hud element widths", test_element_widths },
		    { "hud element option", test_element_option },
		    { "hud element leaves", test_element_leaves },
		};
	}

	const add_tests_t add{ tests };
}

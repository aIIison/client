#include "practice/button_stick.h"
#include "tests.h"

#include <cstdint>
#include <vector>

namespace p2sr::tests {
	namespace {
		using namespace practice;

		// the entities: the players come first, a cube and the button later.
		constexpr std::int32_t blue{ 1 };
		constexpr std::int32_t orange{ 2 };
		constexpr std::int32_t cube{ 60 };
		constexpr std::int32_t button{ 90 };

		// Team Retrieval's floor button and who plays there.
		struct fake_level_t : ButtonStick {
			bool m_plays_orange{ true };

			// what is on the button, and the taps it got: always as the orange player.
			std::vector< std::int32_t > m_on;
			std::int32_t                m_reads{ };
			std::int32_t                m_taps{ };

			std::int32_t m_tick{ 100 };

			bool plays_orange( ) const override {
				return m_plays_orange;
			}

			bool read_button( std::int32_t index, floor_button_t& found ) override {
				++m_reads;
				if( index != button )
					return false;

				found = { static_cast< std::int32_t >( m_on.size( ) ), m_on.empty( ) ? -1 : m_on.front( ) };
				return true;
			}

			bool press_and_release( std::int32_t index ) override {
				m_taps += index == button ? 1 : 100;
				return true;
			}

			// the next ticks, with that on the button.
			void ticks( std::int32_t count, const std::vector< std::int32_t >& on ) {
				m_on = on;
				for( std::int32_t tick = 0; tick < count; ++tick )
					on_tick( { m_tick++ } );
			}

			// a hop onto the free button and off it again: the taps it gave.
			std::int32_t hop( std::int32_t length, const std::vector< std::int32_t >& on ) {
				const std::int32_t before = m_taps;
				ticks( 3, { } );
				ticks( length, on );
				ticks( 3, { } );

				return m_taps - before;
			}
		};

		// one tick on it gives one press and release, each time anew; a longer stand gives none.
		bool test_one_tick( ) {
			fake_level_t level;
			if( level.hop( 1, { orange } ) != 1 || level.hop( 1, { orange } ) != 1 )
				return false;

			return level.hop( 2, { orange } ) == 0 && level.hop( 3, { orange } ) == 0 && level.hop( 60, { orange } ) == 0;
		}

		// only orange's own hop, alone on the button from its first tick to its last.
		bool test_not_alone( ) {
			fake_level_t level;
			const bool   others = level.hop( 1, { blue } ) == 0 && level.hop( 1, { cube } ) == 0 &&
			                    level.hop( 1, { orange, blue } ) == 0 && level.hop( 1, { blue, orange } ) == 0 &&
			                    level.hop( 1, { orange, cube } ) == 0;

			// hopped onto a button that was down, and one that stays down or gets a cube after it.
			level.ticks( 3, { cube } );
			level.ticks( 1, { cube, orange } );
			level.ticks( 3, { cube } );
			level.ticks( 1, { orange } );
			level.ticks( 3, { } );
			level.ticks( 1, { orange } );
			level.ticks( 3, { cube } );
			level.ticks( 3, { } );

			return others && level.m_taps == 0;
		}

		// a restart or a loaded savestate sets the server's tick: what was on the button before doesn't count.
		bool test_starts_afresh( ) {
			fake_level_t level;
			level.ticks( 3, { } );

			// down in the savestate, and let go of a tick after its load.
			level.m_tick = 40;
			level.ticks( 1, { orange } );
			level.ticks( 3, { } );
			if( level.m_taps != 0 )
				return false;

			// left a tick after it went down, but in the savestate it is free.
			level.ticks( 1, { orange } );
			level.m_tick = 40;
			level.ticks( 3, { } );
			if( level.m_taps != 0 )
				return false;

			// after it the hops count again.
			return level.hop( 1, { orange } ) == 1;
		}

		// nothing is even read while somebody else plays orange.
		bool test_only_orange( ) {
			fake_level_t level;

			level.m_plays_orange = false;
			if( level.hop( 1, { orange } ) != 0 || level.m_reads != 0 )
				return false;

			level.m_plays_orange = true;
			return level.hop( 1, { orange } ) == 1;
		}

		// off, a feature hears nothing.
		bool test_hears_when_on( ) {
			Events       events;
			fake_level_t level;

			level.use( { &events } );
			level.install( );

			events.dispatch( server_tick_event_t{ 1 } );
			const bool off = level.m_reads == 0;

			level.switch_to( true );
			events.dispatch( server_tick_event_t{ 2 } );

			return off && level.m_reads > 0;
		}

		bool test_status( ) {
			fake_level_t level;

			level.switch_to( true );
			level.hop( 1, { orange } );
			if( level.status( ) != "button sticks: watches 1 floor buttons, 1 sticks" )
				return false;

			level.switch_to( false );
			return level.status( ) == "button sticks: nothing watched, 1 sticks";
		}

		constexpr test_t tests[]{
		    { "button stick one tick", test_one_tick },
		    { "button stick not alone", test_not_alone },
		    { "button stick starts afresh", test_starts_afresh },
		    { "button stick only orange", test_only_orange },
		    { "button stick hears when on", test_hears_when_on },
		    { "button stick status", test_status },
		};
	}

	const add_tests_t add{ tests };
}

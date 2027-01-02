#include "practice/button_stick.h"

#include "fake_game/test_client.h"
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

		// Team Retrieval's floor button, in a game where the player has both robots.
		struct level_t {
			TestClient   m_client;
			FakeGame&    m_game{ m_client.game( ) };
			ButtonStick& m_sticks{ m_client.get< ButtonStick >( ) };
			bool         m_started{ };
			std::int32_t m_tick{ 100 };

			level_t( ) {
				m_game.enter( "mp_coop_come_along" );
				m_game.m_partner           = coop_partner_t::splitscreen;
				m_game.m_buttons[ button ] = { 0, -1 };

				m_started = m_client.start< ButtonStick >( );
				m_client.client( ).apply_mode( run_mode_t::practice );
			}

			// the next ticks, with that on the button.
			void ticks( std::int32_t count, const std::vector< std::int32_t >& on ) {
				m_game.m_buttons[ button ] = { static_cast< std::int32_t >( on.size( ) ), on.empty( ) ? -1 : on.front( ) };

				for( std::int32_t tick = 0; tick < count; ++tick )
					m_client.events( ).dispatch( server_tick_event_t{ m_tick++ } );
			}

			// how often the button was pressed and released, which only orange may do.
			std::size_t taps( ) const {
				for( const auto& [ tapped, player ] : m_game.m_taps ) {
					if( tapped != button || player != 1 )
						return 100;
				}

				return m_game.m_taps.size( );
			}

			// a hop onto the free button and off it again: the taps it gave.
			std::size_t hop( std::int32_t length, const std::vector< std::int32_t >& on ) {
				const std::size_t before = taps( );
				ticks( 3, { } );
				ticks( length, on );
				ticks( 3, { } );

				return taps( ) - before;
			}
		};

		// one tick on it gives one press and release, each time anew; a longer stand gives none.
		bool test_one_tick( ) {
			level_t level;
			if( level.hop( 1, { orange } ) != 1 || level.hop( 1, { orange } ) != 1 )
				return false;

			return level.hop( 2, { orange } ) == 0 && level.hop( 3, { orange } ) == 0 && level.hop( 60, { orange } ) == 0;
		}

		// only orange's own hop, alone on the button from its first tick to its last.
		bool test_not_alone( ) {
			level_t    level;
			const bool others = level.hop( 1, { blue } ) == 0 && level.hop( 1, { cube } ) == 0 &&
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

			return others && level.taps( ) == 0 && level.hop( 1, { orange } ) == 1;
		}

		// a restart or a loaded savestate sets the server's tick: what was on the button before doesn't count.
		bool test_starts_afresh( ) {
			level_t level;
			level.ticks( 3, { } );

			// down in the savestate, and let go of a tick after its load.
			level.m_tick = 40;
			level.ticks( 1, { orange } );
			level.ticks( 3, { } );
			if( level.taps( ) != 0 )
				return false;

			// left a tick after it went down, but in the savestate it is free.
			level.ticks( 1, { orange } );
			level.m_tick = 40;
			level.ticks( 3, { } );
			if( level.taps( ) != 0 )
				return false;

			// after it the hops count again.
			return level.hop( 1, { orange } ) == 1;
		}

		// nothing is even read while somebody else plays orange.
		bool test_only_orange( ) {
			level_t level;

			level.m_game.m_partner = coop_partner_t::p2sr;
			if( level.hop( 1, { orange } ) != 0 || level.m_game.m_button_reads != 0 )
				return false;

			level.m_game.m_partner = coop_partner_t::splitscreen;
			return level.hop( 1, { orange } ) == 1;
		}

		// it hears nothing in Run mode.
		bool test_hears_when_on( ) {
			level_t level;
			if( !level.m_started )
				return false;

			level.m_client.client( ).apply_mode( run_mode_t::run );
			level.ticks( 1, { } );
			const bool off = level.m_game.m_button_reads == 0;

			level.m_client.client( ).apply_mode( run_mode_t::practice );
			level.ticks( 1, { } );

			return off && level.m_game.m_button_reads > 0;
		}

		bool test_status( ) {
			level_t level;

			level.hop( 1, { orange } );
			if( level.m_sticks.status( ) != "button sticks: watches 1 floor buttons, 1 sticks" )
				return false;

			level.m_client.client( ).apply_mode( run_mode_t::run );
			return level.m_sticks.status( ) == "button sticks: nothing watched, 1 sticks";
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

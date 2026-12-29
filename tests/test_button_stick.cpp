#include "callback.h"
#include "feature_table.h"
#include "practice/button_stick.h"
#include "tests.h"

#include <cstdint>
#include <cstring>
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
		struct fake_level_t {
			run_mode_t     m_mode{ run_mode_t::practice };
			coop_partner_t m_partner{ coop_partner_t::splitscreen };
			std::int32_t   m_recorded{ -1 };
			bool           m_run_plays{ };

			// what is on the button, and the taps it got: always as the orange player.
			std::vector< std::int32_t > m_on;
			std::int32_t                m_reads{ };
			std::int32_t                m_taps{ };

			ButtonStick  m_stick;
			std::int32_t m_tick{ 100 };

			bool active( ) const {
				return feature_active( feature_t::button_stick, 1, true, m_mode );
			}

			coop_partner_t partner( ) const {
				return m_partner;
			}

			std::int32_t recorded( ) const {
				return m_recorded;
			}

			bool run_plays( ) const {
				return m_run_plays;
			}

			bool floor_button( std::int32_t index, floor_button_t& found ) {
				++m_reads;
				if( index != button )
					return false;

				found = { static_cast< std::int32_t >( m_on.size( ) ), m_on.empty( ) ? -1 : m_on.front( ) };
				return true;
			}

			bool tap( std::int32_t index, std::int32_t player ) {
				m_taps += index == button && player == 1 ? 1 : 100;
				return true;
			}

			fake_level_t( ) {
				button_stick_sources_t sources{ };
				sources.m_active    = member_callback< &fake_level_t::active >;
				sources.m_partner   = member_callback< &fake_level_t::partner >;
				sources.m_recorded  = member_callback< &fake_level_t::recorded >;
				sources.m_run_plays = member_callback< &fake_level_t::run_plays >;
				sources.m_button    = member_callback< &fake_level_t::floor_button >;
				sources.m_tap       = member_callback< &fake_level_t::tap >;
				sources.m_context   = this;

				m_stick.install( sources );
			}

			// the next ticks, with that on the button.
			void ticks( std::int32_t count, const std::vector< std::int32_t >& on ) {
				m_on = on;
				for( std::int32_t tick = 0; tick < count; ++tick )
					m_stick.on_tick( m_tick++ );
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

		// nothing is even read in Run mode, online, in single player, and with a run that plays orange.
		bool test_only_orange_in_practice( ) {
			fake_level_t level;

			level.m_mode = run_mode_t::run;
			if( level.hop( 1, { orange } ) != 0 )
				return false;

			level.m_mode = run_mode_t::practice;
			for( const coop_partner_t partner :
			     { coop_partner_t::none, coop_partner_t::unknown, coop_partner_t::stock, coop_partner_t::p2sr } ) {
				level.m_partner = partner;
				if( level.hop( 1, { orange } ) != 0 )
					return false;
			}

			level.m_partner  = coop_partner_t::splitscreen;
			level.m_recorded = 1;
			if( level.hop( 1, { orange } ) != 0 )
				return false;

			level.m_recorded  = 0;
			level.m_run_plays = true;
			if( level.hop( 1, { orange } ) != 0 || level.m_reads != 0 )
				return false;

			// with the partner on blue, and the takeover over, orange is the player's.
			level.m_run_plays = false;
			return level.hop( 1, { orange } ) == 1;
		}

		bool test_status( ) {
			fake_level_t level;
			char         text[ 80 ];

			level.hop( 1, { orange } );
			level.m_stick.status( text, sizeof( text ) );
			if( std::strcmp( text, "watches 1 floor buttons, 1 sticks" ) != 0 )
				return false;

			level.m_mode = run_mode_t::run;
			level.m_stick.status( text, sizeof( text ) );
			return std::strcmp( text, "nothing watched, 1 sticks" ) == 0;
		}

		constexpr test_t tests[]{
		    { "button stick one tick", test_one_tick },
		    { "button stick not alone", test_not_alone },
		    { "button stick starts afresh", test_starts_afresh },
		    { "button stick only orange in practice", test_only_orange_in_practice },
		    { "button stick status", test_status },
		};
	}

	test_table_t button_stick_tests( ) noexcept {
		return make_table( tests );
	}
}

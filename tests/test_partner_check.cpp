#include "partner_check/compare.h"
#include "tests.h"

#include <algorithm>
#include <string>

// tools/partner_check on made-up tracks: the run walks along x, 10 units a tick, and presses a plate on tick 20.
namespace p2sr::tests {
	namespace {
		using partner_check::kind_t;

		demos::track_moment_t at( std::int32_t tick, float x, bool ducked = false ) {
			return { tick, { x, 0.0f, 0.0f }, { }, ducked };
		}

		partner_check::run_t walking_run( ) {
			partner_check::run_t run;

			for( std::int32_t tick = 0; tick < 100; ++tick )
				run.m_partner.m_moments.push_back( at( tick, static_cast< float >( tick ) * 10.0f ) );

			run.m_partner_changes = { { 20, "plate", { 200.0f, 0.0f, 0.0f }, true } };
			return run;
		}

		// the run's walk with a wait of 500 ticks at tick 10.
		partner_check::session_t waiting_session( ) {
			partner_check::session_t session;

			for( std::int32_t tick = 0; tick < 600; ++tick ) {
				const std::int32_t walked = std::min( tick, 10 ) + std::max( tick - 510, 0 );
				session.m_partner.m_moments.push_back( at( tick, static_cast< float >( walked ) * 10.0f ) );
			}

			session.m_partner.m_grounds = { { 0, 0 } };
			session.m_partner_changes   = { { 520, "plate", { 200.0f, 0.0f, 0.0f }, true } };
			return session;
		}
	}

	bool test_wait( ) {
		const auto run     = walking_run( );
		const auto session = waiting_session( );
		const auto ticks   = partner_check::follow( session.m_partner, run.m_partner );

		return ticks[ 300 ] == 10 && ticks[ 550 ] == 50 && partner_check::compare( session, run ).empty( );
	}

	bool test_differences( ) {
		const auto run     = walking_run( );
		auto       session = waiting_session( );

		// crouched in the air for two ticks, off to the side for one, and the player presses the plate.
		session.m_partner.m_moments[ 530 ].m_ducked       = true;
		session.m_partner.m_moments[ 531 ].m_ducked       = true;
		session.m_partner.m_moments[ 560 ].m_position.m_y = 100.0f;
		session.m_partner.m_grounds                       = { { 0, 0 }, { 525, -1 }, { 540, 0 } };
		session.m_player_changes                          = session.m_partner_changes;
		session.m_partner_changes                         = { { 570, "door", { }, true } };

		const auto differences = partner_check::compare( session, run );

		if( differences.size( ) != 4 )
			return false;

		const auto& crouch  = differences[ 0 ];
		const auto& off     = differences[ 1 ];
		const auto& missing = differences[ 2 ];
		const auto& extra   = differences[ 3 ];

		return crouch.m_kind == kind_t::crouch && crouch.m_first == 530 && crouch.m_last == 531 &&
		       off.m_kind == kind_t::off && off.m_first == 560 && missing.m_kind == kind_t::missing &&
		       missing.m_text.find( "the player did" ) != std::string::npos && extra.m_kind == kind_t::extra &&
		       extra.m_run_tick == 70;
	}

	namespace {
		const test_t tests[]{
		    { "partner check matches through a wait", test_wait },
		    { "partner check names each difference", test_differences },
		};
		const add_tests_t add{ tests };
	}
}

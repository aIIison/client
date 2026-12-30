#include "leaderboard_guard.h"

#include "client.h"
#include "client_callbacks.h"
#include "run/timer.h"

#include <cstdio>
#include <string>

namespace p2sr {
	LeaderboardGuard::LeaderboardGuard( ) : SelfAdding{ "leaderboard_guard", stage_t::timer } {
		after< timer::Timer >( );
	}

	// the game uploads only a finish that counts, and never in test mode.
	void LeaderboardGuard::install( ) {
		sources_t sources{ };
		sources.m_context = &client( );
		sources.m_events  = &events( );
		sources.m_allowed = component_callback< &LeaderboardGuard::may_upload >;
		sources.m_failed  = component_callback< &LeaderboardGuard::list_problem >;

		if( !install( sources ) )
			fail( "it couldn't start: the game's own upload can't be blocked" );
	}

	cm::upload_check_t LeaderboardGuard::upload_check( ) const {
		const timer::Timer& timer   = get< timer::Timer >( );
		const bool          attempt = timer.state( ) != timer::timer_state_t::idle;

		return { client( ).test_mode( ), attempt, timer.practice( ), timer.not_legal( ) };
	}

	bool LeaderboardGuard::may_upload( const char*& why ) const {
		return cm::may_upload( upload_check( ), why );
	}

	void LeaderboardGuard::list_problem( const char* why ) {
		client( ).require( false, ( std::string{ "leaderboard guard: " } + why ).c_str( ) );
	}

	std::string LeaderboardGuard::status( ) const {
		const char* why{ };
		const bool  counts = may_upload( why );

		char line[ 400 ];
		std::snprintf( line, sizeof( line ),
		               "leaderboard guard: %s; this attempt: %s; %u kept from the boards, %u let through",
		               hooked( ) ? "hooked" : "not hooked, the game's own upload can't be blocked",
		               counts ? "may go to the boards" : why, static_cast< unsigned >( kept( ) ),
		               static_cast< unsigned >( passed( ) ) );

		return line;
	}
}

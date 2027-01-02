#include "run_mode_test_support.h"

#include "loading/load_uncap.h"
#include "private_member.h"

namespace p2sr::tests {
	namespace {
		std::vector< Component* > Components::* g_screens{ };
		run_mode::game_setup_t RunMode::* g_setup{ };
		LoadUncapValue LoadUncap::* g_frame_cap{ };
	}

	template struct private_member_t< g_screens, &Components::m_order >;
	template struct private_member_t< g_setup, &RunMode::m_game >;
	template struct private_member_t< g_frame_cap, &LoadUncap::m_value >;

	run_rig_t::run_rig_t( ) {
		( m_client.client( ).components( ).*g_screens ).push_back( &m_badges );

		m_game.m_variables[ "sv_cheats" ]      = "0";
		m_game.m_variables[ "host_timescale" ] = "1";
	}

	bool run_rig_t::install( ) {
		if( !m_client.start< RunMode >( ) )
			return false;

		// the build with the tests is a development build, whose runs are never legal.
		( m_run_mode.*g_setup ).m_development_build = false;
		same_setup( );

		// the first frame finds the game's settings.
		m_client.frame( );

		return true;
	}

	void run_rig_t::set_cap_lifted( bool lifted ) {
		LoadUncapValue& cap = m_client.get< LoadUncap >( ).*g_frame_cap;

		if( lifted )
			cap.lift( "300", 300.0f );
		else
			cap.restore( 0.0f );
	}
}

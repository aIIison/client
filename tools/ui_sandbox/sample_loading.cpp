#include "sample_loading.h"

#include "sandbox_common.h"

namespace p2sr::sandbox {
	namespace {
		// the engine's last progress stage, and how long each one shows here.
		constexpr std::int32_t last_stage{ 26 };
		constexpr auto         stage_time = std::chrono::milliseconds{ 500 };
	}

	SampleLoading::SampleLoading( Ui& ui )
	    : m_ui( ui ) {
	}

	bool SampleLoading::start( const std::string& badge ) {
		if( !m_screen.install( { &m_ui, &m_events, nullptr, nullptr, nullptr } ) )
			return false;

		const run_mode::badge_t shown = sample_badge( badge, sample_mode( badge ) );
		m_screen.set_badge( shown.m_text, shown.m_level == run_mode::badge_level_t::legal );
		m_stage      = 9;
		m_last_stage = std::chrono::steady_clock::now( );
		if( !m_screen.begin( "sp_a2_laser_over_goo", true ) )
			return false;

		m_screen.progress( m_stage );
		return true;
	}

	void SampleLoading::tick( ) {
		const auto now = std::chrono::steady_clock::now( );
		if( !m_screen.showing( ) || now - m_last_stage < stage_time )
			return;

		m_last_stage = now;
		if( ++m_stage > last_stage ) {
			m_stage = 0;
			m_screen.begin( "sp_a2_laser_over_goo", true );
		}
		m_screen.progress( m_stage );
	}
}

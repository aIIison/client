#include "sample_loading.h"

#include "sandbox_common.h"

namespace p2sr::sandbox {
	namespace {
		// the engine's last progress stage, and how long each one shows here.
		constexpr std::int32_t last_stage{ 26 };
		constexpr double       stage_seconds{ 0.5 };
	}

	SampleLoading::SampleLoading( Ui& ui )
	    : m_ui( ui ) {
	}

	bool SampleLoading::start( const std::string& badge ) {
		if( !m_screen.install( { &m_ui, &m_events, nullptr, nullptr, nullptr } ) )
			return false;

		const run_mode::badge_t shown = sample_badge( badge, sample_mode( badge ) );
		m_screen.set_badge( shown );
		m_stage = 9;
		if( !m_screen.begin( "sp_a2_laser_over_goo", true ) )
			return false;

		m_screen.progress( m_stage );
		return true;
	}

	bool SampleLoading::start_boot( const std::string& stage ) {
		loading::BootScreen::sources_t sources{ };
		sources.m_ui     = &m_ui;
		sources.m_events = &m_events;
		if( !m_boot.install( sources ) )
			return false;

		m_boot.stage( stage.c_str( ) );
		return true;
	}

	void SampleLoading::tick( double seconds ) {
		// the boot screen's bar eases on with every stage, here every frame.
		if( m_boot.showing( ) ) {
			m_boot.stage( nullptr );
			return;
		}
		if( m_last_stage < 0.0 )
			m_last_stage = seconds;
		if( !m_screen.showing( ) || seconds - m_last_stage < stage_seconds )
			return;

		m_last_stage = seconds;
		if( ++m_stage > last_stage ) {
			m_stage = 0;
			m_screen.begin( "sp_a2_laser_over_goo", true );
		}
		m_screen.progress( m_stage );
	}
}

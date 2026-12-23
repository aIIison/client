#include "sample_loading.h"

#include "display_format.h"
#include "sandbox_common.h"

namespace p2sr::sandbox {
	namespace {
		// the engine's last progress stage, and how long each one shows here.
		constexpr std::int32_t last_stage{ 26 };
		constexpr double       stage_seconds{ 0.5 };

		// a fullgame run's time: 1:02:43.52 at 60 ticks a second.
		bool run_time( void*, char* text, std::size_t size ) {
			display::format_time( 225812, text, size );
			return true;
		}
	}

	SampleLoading::SampleLoading( Ui& ui ) : m_ui( ui ) {
	}

	bool SampleLoading::start( const std::string& badge, bool fullgame ) {
		// a fullgame load shows the run's time.
		loading::LoadingScreen::sources_t sources{ };
		sources.m_ui     = &m_ui;
		sources.m_events = &m_events;

		if( fullgame )
			sources.m_run_time = &run_time;

		if( !m_screen.install( sources ) )
			return false;

		// show the badge and the load under way, part of it done.
		m_screen.set_badge( sample_badge( badge, sample_mode( badge ) ) );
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

	bool SampleLoading::start_switching( bool instant ) {
		return m_switching.install( m_ui, m_events ) &&
		       m_switching.open( instant ? "Switching to instant savestates\xE2\x80\xA6"
		                                 : "Switching to runs\xE2\x80\xA6" );
	}

	void SampleLoading::tick( double seconds ) {
		// the boot screen's bar eases on with every stage, here every frame.
		if( m_boot.showing( ) ) {
			m_boot.stage( nullptr );
			return;
		}

		// on to the next stage once this one has shown long enough.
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

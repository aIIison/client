#include "sample_practice.h"

#include "sandbox_common.h"

#include <cstdio>

namespace p2sr::sandbox {
	SamplePractice::SamplePractice( Ui& ui )
	    : m_ui( ui ) {
	}

	bool SamplePractice::start( const std::string& badge ) {
		// the screen opens where the last practice map was: Fizzler Intro.
		const setting_id_t last = m_config.add( { practice::PracticeScreen::last_map_setting, "client", "Practice", "Last practice map", "", setting_type_t::text, 0.0, 0.0, 0.0, "", false } );
		m_config.set_text( last, "sp_a2_fizzler_intro" );

		practice::PracticeScreen::sources_t sources{ };
		sources.m_ui      = &m_ui;
		sources.m_config  = &m_config;
		sources.m_events  = &m_events;
		sources.m_actions = { &start_map, this };
		if( !m_screen.install( sources ) )
			return false;

		const run_mode_t        mode  = sample_mode( badge );
		const run_mode::badge_t shown = sample_badge( badge, mode );
		m_screen.set_badge( shown.m_text, shown.m_level == run_mode::badge_level_t::legal );

		return m_screen.open( );
	}

	bool SamplePractice::start_map( void* context, const char* map ) {
		char text[ 160 ];
		std::snprintf( text, sizeof( text ), "The game would switch to practice and start %s now", map );
		static_cast< SamplePractice* >( context )->m_ui.toast( text, toast_t::success );
		return true;
	}
}

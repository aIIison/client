#include "sample_pause.h"

#include "sandbox_common.h"
#include "text.h"

#include <cstdio>

namespace p2sr::sandbox {
	namespace {
		// about a second at 60 fps.
		constexpr int reopen_frames = 60;
	}

	SamplePause::SamplePause( Ui& ui )
	    : m_ui( ui ) {
	}

	SamplePause::~SamplePause( ) {
		m_screen.remove( );
	}

	void SamplePause::say( void* context, const char* text ) {
		static_cast< SamplePause* >( context )->m_ui.toast( text, toast_t::success );
	}

	bool SamplePause::start( const std::string& badge ) {
		copy_text( m_state.m_map, "sp_a1_intro2" );
		m_state.m_challenge_mode = true;
		m_badge                  = badge;
		m_mode                   = sample_mode( badge );

		pause::pause_actions_t actions{ };
		actions.m_context = this;
		actions.m_resume  = []( void* context ) {
            say( context, "The game would unpause now (gameui_hide)" );
            return true;
		};
		actions.m_restart = []( void* context ) {
			say( context, "The game would unpause and restart the chamber now" );
			return true;
		};
		actions.m_settings = []( void* context ) {
			say( context, "The settings screen would open over the menu" );
			return true;
		};
		actions.m_exit = []( void* context ) {
			say( context, "The game would leave the map for the main menu now" );
			return true;
		};
		actions.m_quit = []( void* context ) {
			say( context, "The game would quit now" );
		};
		actions.m_set_mode = []( void* context, run_mode_t mode ) {
			auto& sample  = *static_cast< SamplePause* >( context );
			sample.m_mode = mode;
			sample.m_events.dispatch( mode_changed_event_t{ mode, mode == run_mode_t::run ? run_mode_t::practice : run_mode_t::run } );
			const run_mode::badge_t shown = sample_badge( sample.m_badge, mode );
			sample.m_screen.set_badge( shown.m_text, shown.m_level == run_mode::badge_level_t::legal );
		};
		actions.m_load_chamber = []( void* context, const char* map ) {
			char text[ 96 ];
			std::snprintf( text, sizeof( text ), "The game would load %s in this session now", map );
			say( context, text );
			return true;
		};
		if( !m_screen.install( { &m_ui, &m_events, &m_state, actions, &m_store } ) )
			return false;

		if( m_mode == run_mode_t::practice )
			m_events.dispatch( mode_changed_event_t{ run_mode_t::practice, run_mode_t::run } );
		const run_mode::badge_t shown = sample_badge( badge, m_mode );
		m_screen.set_badge( shown.m_text, shown.m_level == run_mode::badge_level_t::legal );

		return m_screen.open( );
	}

	void SamplePause::frame( ) {
		m_events.dispatch( frame_event_t{ 0, 0.0f, &m_state } );
		if( m_screen.showing( ) ) {
			m_closed_frames = 0;
			return;
		}
		if( ++m_closed_frames >= reopen_frames )
			m_screen.open( );
	}
}

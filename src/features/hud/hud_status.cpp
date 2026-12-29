#include "hud_elements.h"

#include "text.h"

#include <cstring>
#include <iterator>

// the HUD's status chips: the run badge, and that a demo is recorded.
namespace p2sr::hud {
	namespace {
		constexpr option_t status_table[]{
		    on( "badge", "Run status" ),
		    on( "recording", "Recording demo" ),
		};
	}

	const option_table_t status_options{ status_table, std::size( status_table ) };

	void Hud::bind_status( model_binder_t& bind ) {
		bind.value( "status", m_status );
		bind.value( "status_level", m_status_level );
		bind.value( "recording", m_recording );
	}

	void Hud::set_badge( const char* text, run_mode::badge_level_t level ) {
		if( !text )
			return;

		copy_text( m_badge, text );
		m_badge_level = level;
		show_status( );
	}

	// the chip as shown: the badge, or "Demo" while one plays.
	void Hud::show_status( ) {
		// a demo reads as practice.
		const char* text  = m_playback ? "Demo" : m_badge;
		const char* level = run_mode::level_class( m_playback ? run_mode::badge_level_t::practice : m_badge_level );
		if( std::strcmp( level, m_status_level ) == 0 && std::strcmp( text, m_status ) == 0 )
			return;

		// show the new one, once there is a document to show it.
		copy_text( m_status, text );
		copy_text( m_status_level, level );

		if( m_model != invalid_model ) {
			push( "status" );
			push( "status_level" );
		}
	}

	void Hud::update_status( const game_state_t& state ) {
		// the badge comes through set_badge( ), and says "Demo" while one plays.
		if( state.m_demo_playback != m_playback ) {
			m_playback = state.m_demo_playback;
			show_status( );
		}

		if( state.m_demo_recording != m_recording || m_first ) {
			m_recording = state.m_demo_recording;
			push( "recording" );
		}
	}
}

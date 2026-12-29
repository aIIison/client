#include "hud_status.h"

#include "text.h"

namespace p2sr::hud {
	StatusElement::StatusElement( ) : HudElement{ "status", "Status chips" } {
		place( anchor_t::top_right, -margin_x, margin_y );
		placed_before( 0.805f, 0.044f );

		option( on( "badge", "Run status" ) );
		option( on( "recording", "Recording demo" ) );

		value( "status", m_text );
		value( "status_level", m_level );
		value( "recording", m_recording );
	}

	void StatusElement::set_badge( const char* text, run_mode::badge_level_t level ) {
		copy_text( m_badge, text );
		m_badge_level = level;
	}

	void StatusElement::update( const hud_frame_t& frame ) {
		const bool demo = frame.m_state.m_demo_playback;

		copy_text( m_text, demo ? "Demo" : m_badge );
		copy_text( m_level, run_mode::level_class( demo ? run_mode::badge_level_t::practice : m_badge_level ) );
		m_recording = frame.m_state.m_demo_recording;
	}
}

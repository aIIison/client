#include "hud_jump_stats.h"

namespace p2sr::hud {
	namespace {
		// what the editor shows before any jump.
		constexpr jump_t sample_jump{ 312.0f, 18.0f, 248.6f, 45.3f };
	}

	JumpStatsElement::JumpStatsElement( ) : HudElement{ "jump_stats", "Jump stats" } {
		// at the left edge's middle, with the strafe sync below it.
		place( anchor_t::left, margin_x, -0.041f );
		off_by_default( );
		practice_only( );

		option( on( "gain", "Speed gain" ) );
		option( on( "takeoff", "Takeoff speed" ) );
		option( on( "distance", "Distance" ) );
		option( on( "height", "Height" ) );
		option( title_option );
		option( labels_option );
		option( layout_option );

		number( "gain", m_gain.m_text );
		number( "takeoff", m_takeoff.m_text );
		number( "distance", m_distance.m_text );
		number( "height", m_height.m_text );
		value( "gained", m_gained );
		value( "lost", m_lost );
		value( "jumped", m_jumped );
	}

	void JumpStatsElement::update( const hud_frame_t& frame ) {
		// the editor shows it in a run too, which isn't followed.
		if( frame.m_practice )
			m_jumps.sample( frame.m_player, frame.m_state.m_tick );

		m_jumped = m_jumps.landed( ) || frame.m_editing;

		const jump_t jump = m_jumps.landed( ) ? m_jumps.last( ) : sample_jump;

		// speeds in whole units, distance and height to a tenth.
		read_gain( m_gain, jump.m_gain, m_jumped );
		read_axis( m_takeoff, jump.m_takeoff_speed, m_jumped, 0 );
		read_axis( m_distance, jump.m_distance, m_jumped, 1 );
		read_axis( m_height, jump.m_height, m_jumped, 1 );

		m_gained = m_jumped && m_gain.m_steps > 0;
		m_lost   = m_jumped && m_gain.m_steps < 0;
	}
}

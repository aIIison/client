#include "hud_strafe_sync.h"

#include <cstdint>

namespace p2sr::hud {
	namespace {
		// what the editor shows before any jump.
		constexpr std::int32_t sample_sync{ 82 };
	}

	StrafeSyncElement::StrafeSyncElement( ) : HudElement{ "strafe_sync", "Strafe sync" } {
		place( anchor_t::left, margin_x, 0.053f );
		off_by_default( );
		practice_only( );

		option( title_option );
		number( "sync", m_sync.m_text );
	}

	void StrafeSyncElement::update( const hud_frame_t& frame ) {
		// the editor shows it in a run too, which isn't followed.
		if( frame.m_practice )
			m_jumps.sample( frame.m_player, frame.m_state.m_tick );

		const bool sample = frame.m_editing && !m_jumps.landed( );

		read_percent( m_sync, sample ? sample_sync : sync_percent( m_jumps.sync( ) ) );
	}
}

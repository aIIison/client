#pragma once

#include "hud_element.h"
#include "hud_movement.h"

// how much of the last jump the view turned the way the strafe key pushed, in percent.
namespace p2sr::hud {
	class StrafeSyncElement : public HudElement< StrafeSyncElement > {
	public:
		StrafeSyncElement( );

		// a new level's jumps start afresh.
		void level_started( const char* ) override {
			m_jumps.clear( );
		}

		// as shown, for the tests.
		const char* text( ) const noexcept {
			return m_sync.m_text;
		}

	private:
		void comes_on( ) override {
			m_jumps.clear( );
		}

		void update( const hud_frame_t& frame ) override;

		JumpTracker    m_jumps;
		readout_axis_t m_sync{ };
	};
}

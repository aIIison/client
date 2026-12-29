#pragma once

#include "hud_element.h"
#include "hud_movement.h"

// what the player's last jump came to: the speed it gained, its takeoff speed, distance and height.
namespace p2sr::hud {
	class JumpStatsElement : public HudElement< JumpStatsElement > {
	public:
		JumpStatsElement( );

		// a new level's jumps start afresh.
		void level_started( const char* ) override {
			m_jumps.clear( );
		}

		// as shown, for the tests.
		const char* gain_text( ) const noexcept {
			return m_gain.m_text;
		}

		const char* takeoff_text( ) const noexcept {
			return m_takeoff.m_text;
		}

		const char* distance_text( ) const noexcept {
			return m_distance.m_text;
		}

		const char* height_text( ) const noexcept {
			return m_height.m_text;
		}

	private:
		void comes_on( ) override {
			m_jumps.clear( );
		}

		void update( const hud_frame_t& frame ) override;

		JumpTracker m_jumps;

		readout_axis_t m_gain{ };
		readout_axis_t m_takeoff{ };
		readout_axis_t m_distance{ };
		readout_axis_t m_height{ };

		bool m_gained{ };  // more speed than at the takeoff, or less
		bool m_lost{ };
		bool m_jumped{ };  // there is a jump: the numbers have their units
	};
}

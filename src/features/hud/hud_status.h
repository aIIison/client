#pragma once

#include "hud_element.h"
#include "run/run_mode.h"

// the status chips: the run badge, and that a demo is recorded.
namespace p2sr::hud {
	class StatusElement : public HudElement< StatusElement > {
	public:
		StatusElement( );

		// the badge: its text and level (run_mode.h), in its colours (run_mode::level_class). while a demo plays the
		// chip says "Demo" instead, in practice's colours: the badge is about the game being played.
		void set_badge( const char* text, run_mode::badge_level_t level );

	private:
		void update( const hud_frame_t& frame ) override;

		char                    m_badge[ 32 ]{ "Run" };
		run_mode::badge_level_t m_badge_level{ run_mode::badge_level_t::legal };

		// what the document reads.
		char m_text[ 32 ]{ };
		char m_level[ 12 ]{ };
		bool m_recording{ };
	};
}

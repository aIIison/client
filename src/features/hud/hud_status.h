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

		// -- as last shown, for the tests --

		const char* text( ) const noexcept {
			return m_text;
		}

		// "legal", "unverified", "not-legal" or "practice".
		const char* level( ) const noexcept {
			return m_level;
		}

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

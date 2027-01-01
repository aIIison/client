#pragma once

#include "hud/hud_element.h"
#include "viewsnaps.h"

// the viewsnap hint on the HUD (docs/viewsnaps-plan.md, "UI"): a card with the armed snap's kind and
// place in its route, then a row per instruction.
namespace p2sr::viewsnaps {
	class ViewsnapHud : public hud::HudElement< ViewsnapHud > {
	public:
		ViewsnapHud( );

		// Viewsnaps' hint changed.
		void show( const hint_view_t& view );

		// the label of the card's first row, for the tests.
		const char* label_text( ) const noexcept {
			return m_label;
		}

	private:
		// with nothing to show the card fades out with the texts it has.
		bool held( const hud::hud_frame_t& ) const override {
			return !m_has_hint;
		}

		void update( const hud::hud_frame_t& frame ) override;
		void write( const hint_view_t& view );

		bool m_has_hint{ };

		// the card's texts.
		char m_title[ 64 ]{ };
		char m_count[ 16 ]{ };  // "2 of 3"
		char m_label[ 16 ]{ };
		char m_move[ 200 ]{ };
		char m_key[ 32 ]{ };
		char m_aim[ 96 ]{ };
		char m_lock[ 32 ]{ };
		char m_note[ 96 ]{ };

		// each row shows while it has a text; the texts stay while their row fades out.
		bool m_has_count{ };
		bool m_has_move{ };
		bool m_has_key{ };
		bool m_has_aim{ };
		bool m_has_lock{ };
		bool m_has_note{ };
	};
}

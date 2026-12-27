#pragma once

#include "hud/hud.h"
#include "ui.h"
#include "viewsnaps.h"

// the viewsnap hint on the HUD (docs/viewsnaps-plan.md, "UI"): a card with the armed snap's kind and
// place in its route, then a row per instruction. It is a HUD element like the others, so the
// layouts place it; the registry holds it hidden while there is nothing to show.
namespace p2sr::viewsnaps {
	class ViewsnapHud {
	public:
		static constexpr const char* element_id{ "viewsnap" };
		static constexpr const char* model_name{ "viewsnap" };
		static constexpr const char* document{ "screens/hud/viewsnap.rml" };

		ViewsnapHud( ) = default;
		~ViewsnapHud( );
		ViewsnapHud( const ViewsnapHud& )            = delete;
		ViewsnapHud& operator=( const ViewsnapHud& ) = delete;

		bool install( Ui& ui, hud::HudRegistry& registry );
		void remove( );

		// Viewsnaps' hint changed.
		void show( const hint_view_t& view );

		// the label of the card's first row, for the tests.
		const char* label_text( ) const noexcept {
			return m_label;
		}

	private:
		void write( const hint_view_t& view );
		void show_sample( bool on );

		Ui*               m_ui{ };
		hud::HudRegistry* m_registry{ };
		ui_model_t        m_model{ invalid_model };

		bool m_live{ };    // there is a hint to show
		bool m_sample{ };  // an example shows while there is none (the HUD editor)

		// the card's texts, bound to the model.
		char m_title[ 64 ]{ };
		char m_count[ 16 ]{ };  // "2 of 3"
		char m_label[ 16 ]{ };
		char m_move[ 200 ]{ };
		char m_aim[ 96 ]{ };
		char m_lock[ 32 ]{ };
		char m_note[ 96 ]{ };

		// each row shows while it has a text; the texts stay while their row fades out.
		bool m_has_count{ };
		bool m_has_move{ };
		bool m_has_aim{ };
		bool m_has_lock{ };
		bool m_has_note{ };
	};
}

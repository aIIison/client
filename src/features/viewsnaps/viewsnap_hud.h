#pragma once

#include "hud/hud.h"
#include "ui.h"
#include "viewsnaps.h"

// the viewsnap hint on the HUD (docs/viewsnaps-plan.md, "UI"): a card like
// the attempt element's, the armed snap's kind and "2 / 3" on its title row,
// then a row per instruction (which way to move, a mini-snap's aim, the
// locked axis, a warning such as mouse smoothing), in its own document
// (ui/screens/hud/viewsnap.rml) and data model ("viewsnap"), registered with
// the HUD so the layouts show and place it like the others: by default in
// the bottom left corner, as far in from the edges as the status chips. The
// registry holds it hidden (it fades) while no snap is armed or the Show the
// snap hint row is off. Changes only when the feature says the hint changed,
// into fixed buffers.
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

		static void on_hint( void* context, const hint_view_t& view ) {
			static_cast< ViewsnapHud* >( context )->show( view );
		}

	private:
		Ui*               m_ui{ };
		hud::HudRegistry* m_registry{ };
		ui_model_t        m_model{ invalid_model };
		char              m_title[ 64 ]{ };
		char              m_count[ 16 ]{ };  // "2 / 3"
		char              m_label[ 16 ]{ };
		char              m_move[ 200 ]{ };
		char              m_aim[ 96 ]{ };
		char              m_lock[ 32 ]{ };
		char              m_note[ 96 ]{ };

		// each row shows while it has a text; the texts stay while their row fades out.
		bool m_has_count{ };
		bool m_has_move{ };
		bool m_has_aim{ };
		bool m_has_lock{ };
		bool m_has_note{ };
	};
}

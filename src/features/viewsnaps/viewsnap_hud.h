#pragma once

#include "hud/hud.h"
#include "ui.h"
#include "viewsnaps.h"

// the viewsnap hint on the HUD (docs/viewsnaps-plan.md, "UI"): the route,
// "Snap 2 of 3 · 1 up 1 right", a thin bar per axis that fills as the mouse
// nears the snap (#1309), a short note (mouse smoothing, zoom) and a moment's
// "Snap 1 landed", in its own document (ui/screens/hud/viewsnap.rml) and data
// model ("viewsnap"), registered with the HUD so the layouts show and place
// it like the others. The registry holds it hidden (it fades) while no snap
// is armed or the Show the snap hint row is off. Changes only when the
// feature says the hint or the bars changed, into fixed buffers.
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

		// the armed snap's bars moved.
		void meter( const snap_meter_t& meter );

		static void on_hint( void* context, const hint_view_t& view ) {
			static_cast< ViewsnapHud* >( context )->show( view );
		}

		static void on_meter( void* context, const snap_meter_t& meter ) {
			static_cast< ViewsnapHud* >( context )->meter( meter );
		}

	private:
		Ui*               m_ui{ };
		hud::HudRegistry* m_registry{ };
		ui_model_t        m_model{ invalid_model };
		char              m_route[ 64 ]{ };
		char              m_hint[ 200 ]{ };  // "Snap 1 of 2 · 1 up 1 right"
		char              m_note[ 96 ]{ };
		char              m_landed[ 48 ]{ };
		char              m_axis_x[ 16 ]{ };
		char              m_axis_y[ 16 ]{ };
		bool              m_has_note{ };  // the texts stay while their line fades out
		bool              m_has_landed{ };
		bool              m_bar_x{ };
		bool              m_bar_y{ };
		float             m_fill_x{ };  // 0 to 100
		float             m_fill_y{ };
	};
}

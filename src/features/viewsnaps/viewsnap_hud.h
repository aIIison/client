#pragma once

#include "hud/hud.h"
#include "ui.h"
#include "viewsnaps.h"

// the viewsnap hint on the HUD (docs/viewsnaps-plan.md, "UI"): the route,
// "Snap 2 of 3" and which way to move the mouse, in its own document
// (ui/screens/hud/viewsnap.rml) and data model ("viewsnap"), registered
// with the HUD so the layouts show and place it like the others. The
// registry holds it hidden (it fades) while no snap is armed or the Show
// the snap hint row is off. Changes only when the feature says the hint
// changed; nothing runs per frame.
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
		char              m_route[ 64 ]{ };
		char              m_step[ 32 ]{ };
		char              m_hint[ 160 ]{ };
	};
}

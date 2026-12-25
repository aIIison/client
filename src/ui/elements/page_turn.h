#pragma once

#include <RmlUi/Core/Element.h>

// a part of a screen that shows something else as a whole: <page-turn data-attr-page="name"> around it. each time its
// page changes it fades in again (the theme's page-turn animation), scrolled to its top, and what differs in it changes
// at once under that (ui/fold_motion.h).
namespace p2sr {
	class PageTurn : public Rml::Element {
	public:
		explicit PageTurn( const Rml::String& tag ) : Rml::Element( tag ) {
		}

	protected:
		void OnAttributeChange( const Rml::ElementAttributes& changed ) override;
	};

	// makes <page-turn> known to RmlUi: once, after Rml::Initialise (ui_backend.cpp).
	void register_page_turn_element( );
}

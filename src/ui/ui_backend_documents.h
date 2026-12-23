#pragma once

#include <RmlUi/Core.h>

// what more than one part of the UiBackend (ui_backend_*.cpp) asks of
// RmlUi's documents.
namespace p2sr {
	// the property that gives a document the render interface's fade filter,
	// made once (ui_backend_screens.cpp).
	const Rml::Property& fade_property( );

	// the size of a HUD document's content: its body fills the screen, so
	// what counts is how far its children reach from its corner
	// (ui_backend_hud.cpp).
	Rml::Vector2f content_size( Rml::ElementDocument* document );

	// whether element is ancestor or somewhere under it.
	inline bool within( const Rml::Element* element, const Rml::Element* ancestor ) {
		while( element && element != ancestor )
			element = element->GetParentNode( );

		return element != nullptr;
	}
}

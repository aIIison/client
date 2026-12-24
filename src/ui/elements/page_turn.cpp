#include "page_turn.h"

#include <RmlUi/Core/ElementInstancer.h>
#include <RmlUi/Core/Factory.h>

namespace p2sr {
	void PageTurn::OnAttributeChange( const Rml::ElementAttributes& changed ) {
		Rml::Element::OnAttributeChange( changed );

		if( changed.count( "page" ) != 0 )
			SetClass( "turned", !IsClassSet( "turned" ) );
	}

	void register_page_turn_element( ) {
		// never destroyed: the UI shuts down after this file's statics are gone.
		static auto* const instancer = new Rml::ElementInstancerGeneric< PageTurn >;
		Rml::Factory::RegisterElementInstancer( "page-turn", instancer );
	}
}

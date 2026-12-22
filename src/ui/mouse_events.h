#pragma once

#include <RmlUi/Core/EventInstancer.h>

// what the screens' mouse events carry beyond RmlUi's own (screen_input.h):
// RmlUi makes every event through this instancer, which adds
// ui_text_hit::parameter to mouse events inside an element carrying
// ui_text_hit::attribute (text selection, the console), and the
// screen's height and dp ratio to those inside an element carrying
// ui_screen_size::attribute (a drag that sizes something, the console's
// bottom edge), and the mouse's place across an element carrying
// ui_pointer_fraction::attribute to its mouse and drag events (the colour
// picker). Only those events pay for the lookup; every other
// event is made as RmlUi's default instancer makes it.
namespace p2sr {
	class MouseEvents final : public Rml::EventInstancer {
	public:
		Rml::EventPtr InstanceEvent( Rml::Element* target, Rml::EventId id, const Rml::String& type,
		                             const Rml::Dictionary& parameters, bool interruptible ) override;
		void          ReleaseEvent( Rml::Event* event ) override;

	protected:
		// the backend keeps one for the process; nothing to release.
		void Release( ) override {
		}
	};
}

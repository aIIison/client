#pragma once

#include <RmlUi/Core/EventInstancer.h>

// where in its text the mouse is, for screens that select text (the
// console, #311): RmlUi makes every event through this instancer, which
// adds ui_text_hit::parameter (screen_input.h) to mouse events inside an
// element carrying ui_text_hit::attribute. Only those events pay for the
// lookup; every other event is made as RmlUi's default instancer makes it.
namespace p2sr {
	class TextHitEvents final : public Rml::EventInstancer {
	public:
		Rml::EventPtr InstanceEvent( Rml::Element* target, Rml::EventId id, const Rml::String& type, const Rml::Dictionary& parameters, bool interruptible ) override;
		void          ReleaseEvent( Rml::Event* event ) override;

	protected:
		// the backend keeps one for the process; nothing to release.
		void Release( ) override {
		}
	};

	// the byte offset into element's text (its text descendants' text, in
	// order, joined) of the character boundary nearest point, in the
	// context's pixels. 0 for an element without text.
	int text_offset_at( Rml::Element* element, Rml::Vector2f point );
}

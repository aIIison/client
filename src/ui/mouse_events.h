#pragma once

#include <RmlUi/Core/EventInstancer.h>

// what the screens' mouse events carry beyond RmlUi's own. RmlUi makes every event through this
// instancer, which adds to the mouse and drag events inside an element that asks for it with an attribute:
// the text offset, the screen's size or the mouse's place across it (screen_input.h). every other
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

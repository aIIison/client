#pragma once

#include <cstdint>
#include <string>

namespace Rml {
	class ElementDocument;
}

// text fields that report their value only when an edit ends (#310): a text
// input that binds the commit event (data-event-commit="set(row.id,
// ev.value)", a number setting's field) instead of change gets it on Enter,
// or when it loses focus after an edit. while typing, nothing reapplies,
// clamps or reformats the value under the caret; the handler does that
// once, on commit. Escape leaves the field and commits nothing, so it shows
// its value again.
//
// every number control has such a field and steps the same way (#650): Up,
// Down and the page keys in it send the step event, which its handler takes
// like a press of its - and + buttons (number_steps.h):
//   data-event-step="step(row.id, ev.direction, ev.shift_key, ev.alt_key)"
// a click anywhere on the row around it (the number-row attribute) that isn't
// on another control starts typing in it.
namespace p2sr {
	// what happens in a commit field.
	enum class field_event_t : std::uint8_t {
		typed,  // its text changed: a key typed, a cut or a paste
		enter,  // Enter in the field
		left,   // the field lost focus
	};

	// true when the field's commit handler gets the value now. edited is
	// whether the text changed since the last commit, and is kept up to date.
	inline bool commit_now( field_event_t event, bool& edited ) noexcept {
		const bool was_edited = edited;
		edited                = event == field_event_t::typed;

		return event == field_event_t::enter || ( event == field_event_t::left && was_edited );
	}

	// a key in a commit field.
	enum class field_key_t : std::uint8_t {
		typing,   // the field's own (text, Enter, the caret), and no one else's
		passed,   // the screen's too (Tab, function keys)
		cancel,   // leaves the field without committing
		stepped,  // sends the step event
	};

	struct field_action_t {
		field_key_t  m_key;
		std::int32_t m_direction;  // stepped only: -1 or 1
		bool         m_large;      // a page key: ten steps, as Shift
	};

	// key is RmlUi's (ui_key); steps is whether the field takes the step event.
	field_action_t field_key( std::int32_t key, bool steps ) noexcept;

	// make the document's commit fields behave so; once per loaded document.
	void watch_commit_fields( Rml::ElementDocument* document );

	// a commit field a key puts the focus in (the Demos card's name, F2,
	// #878): put <focus-field data-attrif-on="renaming"/> next to it. When
	// the on attribute appears, the first commit field in the element around
	// it takes the focus with its text selected, as a click on its row does;
	// the screen clears the flag when the field loses the focus. makes the
	// element known to RmlUi: once, after Rml::Initialise (ui_backend.cpp).
	void register_focus_field_element( );

	// the UI probe's look at a screen's text fields (UiBackend::request_probe),
	// commit fields and others (a search) alike: each shown one's text, as
	// report lines. action "type <n> <text>" types text into the n-th a key
	// at a time, as a player would, then presses Enter; "leave <n> <text>"
	// takes the focus away instead, and "keys <n> <text>" leaves the field
	// focused and unfinished. anything else types nothing.
	std::string probe_text_fields( Rml::ElementDocument* document, const std::string& action );
}

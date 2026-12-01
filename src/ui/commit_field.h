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
// once, on commit.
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

	// make the document's commit fields behave so; once per loaded document.
	void watch_commit_fields( Rml::ElementDocument* document );

	// the UI probe's look at a screen's text fields (UiBackend::request_probe),
	// commit fields and others (a search) alike: each shown one's text, as
	// report lines. action "type <n> <text>" types text into the n-th a key
	// at a time, as a player would, then presses Enter; "leave <n> <text>"
	// takes the focus away instead, and "keys <n> <text>" leaves the field
	// focused and unfinished. anything else types nothing.
	std::string probe_text_fields( Rml::ElementDocument* document, const std::string& action );
}

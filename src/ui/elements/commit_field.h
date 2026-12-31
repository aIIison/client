#pragma once

#include <cstdint>
#include <string>

namespace Rml {
	class Element;
	class ElementDocument;
}

// text fields that report their value only when an edit ends: data-event-commit="set(row.id, ev.value)" comes on Enter,
// or on losing the focus after an edit; Escape commits nothing. a number's field also binds step (ev.direction,
// ev.shift_key, ev.alt_key), and a click on the number-row around it starts typing in it.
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
		passed,   // the screen's too (function keys)
		cancel,   // leaves the field without committing
		stepped,  // sends the step event
	};

	struct field_action_t {
		field_key_t  m_key;
		std::int32_t m_direction;  // stepped only: -1 or 1
		bool         m_large;      // a page key: ten steps, as Shift
	};

	// key is RmlUi's (ui_key); steps is whether the field takes the step event, and sideways whether Left and Right step
	// too: from a click on its row until the player types or clicks in the text.
	field_action_t field_key( std::int32_t key, bool steps, bool sideways ) noexcept;

	// whether a key in the field is the screen's Undo instead: Ctrl+Z while the field has no text that isn't set yet
	// (edited, as for commit_now).
	bool screen_undo( std::int32_t key, bool control, bool edited ) noexcept;

	// the number-row an element is in, or is itself; null for none.
	Rml::Element* number_row( Rml::Element* element );

	// make the document's commit fields behave so; once per loaded document.
	void watch_commit_fields( Rml::ElementDocument* document );

	// is this a text field? null isn't.
	bool text_field( const Rml::Element* element );

	// Tab in a text field goes to the next one (Shift+Tab to the one before), or out of the only one, and does nothing
	// else. outside them it is the screen's own key and never starts typing in one. Enter gives the keys back to the
	// screen from a field that has the leave-on-enter attribute then. once per loaded document too.
	void watch_field_keys( Rml::ElementDocument* document );

	// <focus-field data-attrif-on="renaming"/> next to a commit field: when the on attribute appears, that field takes
	// the focus with its text selected; the screen clears the flag when it loses it. this makes the element known to
	// RmlUi: once, after Rml::Initialise (ui_backend.cpp).
	void register_focus_field_element( );

	// the UI probe's look at a screen's shown text fields, as report lines. action "type <n> <text>" types into the
	// n-th a key at a time, then presses Enter; "leave <n> <text>" takes the focus away instead, "keys <n> <text>"
	// leaves the field focused and unfinished. anything else types nothing.
	std::string probe_text_fields( Rml::ElementDocument* document, const std::string& action );
}

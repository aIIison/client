#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// key settings hold the engine's key code (ButtonCode_t). These map the UI's
// key events to those codes and the codes to names, without the engine or
// RmlUi headers, and read the bind strings those keys run.
namespace p2sr::settings {
	// "no key": a key setting that isn't bound.
	inline constexpr std::int32_t key_none{ 0 };

	// the engine's codes for the keys the editor treats specially.
	inline constexpr std::int32_t key_backquote{ 57 };
	inline constexpr std::int32_t key_escape{ 70 };
	inline constexpr std::int32_t key_mouse_1{ 107 };
	inline constexpr std::int32_t key_mouse_5{ 111 };
	inline constexpr std::int32_t key_wheel_up{ 112 };
	inline constexpr std::int32_t key_wheel_down{ 113 };

	// the highest code with a name; joystick codes after it aren't bindable here.
	inline constexpr std::int32_t key_last{ key_wheel_down };

	// the engine's own name for a code, as used by bind and the console
	// ("a", "SPACE", "MOUSE1"); null for an unknown or unnamed code.
	const char* engine_key_name( std::int32_t code ) noexcept;

	// a name for people ("A", "Space", "Mouse 1"); "Not bound" for key_none,
	// null for an unknown code.
	const char* key_display_name( std::int32_t code ) noexcept;

	// the engine code for a UI key event's key identifier (RmlUi's
	// KeyIdentifier, which RML hands over as ev.key_identifier); key_none for
	// keys the engine can't bind.
	std::int32_t key_from_ui( std::int32_t key_identifier ) noexcept;

	// the engine code for a UI mouse button (ev.button: 0 left, 1 right,
	// 2 middle, 3 and 4 the side buttons); key_none for others.
	std::int32_t key_from_mouse_button( std::int32_t button ) noexcept;

	// the engine code for a key capture's event (ui/screen_input.h): its
	// arguments key_identifier, button and wheel, as RML hands them over.
	// key_none when it names nothing the engine binds.
	std::int32_t key_from_capture( const char* const* arguments, std::size_t count ) noexcept;

	// the code the engine names so ("SPACE", "mwheeldown"), ignoring case;
	// key_none for none.
	std::int32_t key_named( const char* name ) noexcept;

	// whether a bind holds the command as one of its ';'-separated parts.
	bool bind_has( const char* bind, const char* command ) noexcept;

	// the bind without that part; empty when nothing else was in it.
	std::string bind_without( const char* bind, const char* command );

	// a bind's ';'-separated parts, trimmed, without the empty ones.
	std::vector< std::string > bind_parts( const char* bind );
}

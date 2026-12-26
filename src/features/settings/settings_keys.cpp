#include "settings_keys.h"

#include "keyboard.h"
#include "screen_input.h"
#include "text.h"

#include <cstddef>
#include <cstring>
#include <utility>

// the engine's keys: their codes, their names, and the bind strings they run.
namespace p2sr::settings {
	namespace {
		// the engine's button names, indexed by code: the pointer table in Portal 2's inputsystem.dll (read
		// from the shipped binary; the order is also the public SDK's ButtonCode_t).
		// clang-format off
		constexpr const char* engine_names[]{
		    "",

		    // 1-10: digits, 11-36: letters
		    "0",
		    "1",
		    "2",
		    "3",
		    "4",
		    "5",
		    "6",
		    "7",
		    "8",
		    "9",
		    "a",
		    "b",
		    "c",
		    "d",
		    "e",
		    "f",
		    "g",
		    "h",
		    "i",
		    "j",
		    "k",
		    "l",
		    "m",
		    "n",
		    "o",
		    "p",
		    "q",
		    "r",
		    "s",
		    "t",
		    "u",
		    "v",
		    "w",
		    "x",
		    "y",
		    "z",

		    // 37-52: keypad
		    "KP_INS",
		    "KP_END",
		    "KP_DOWNARROW",
		    "KP_PGDN",
		    "KP_LEFTARROW",
		    "KP_5",
		    "KP_RIGHTARROW",
		    "KP_HOME",
		    "KP_UPARROW",
		    "KP_PGUP",
		    "KP_SLASH",
		    "KP_MULTIPLY",
		    "KP_MINUS",
		    "KP_PLUS",
		    "KP_ENTER",
		    "KP_DEL",

		    // 53-63: punctuation
		    "[",
		    "]",
		    "SEMICOLON",
		    "'",
		    "`",
		    ",",
		    ".",
		    "/",
		    "\\",
		    "-",
		    "=",

		    // 64-87: editing and modifiers
		    "ENTER",
		    "SPACE",
		    "BACKSPACE",
		    "TAB",
		    "CAPSLOCK",
		    "NUMLOCK",
		    "ESCAPE",
		    "SCROLLLOCK",
		    "INS",
		    "DEL",
		    "HOME",
		    "END",
		    "PGUP",
		    "PGDN",
		    "PAUSE",
		    "SHIFT",
		    "RSHIFT",
		    "ALT",
		    "RALT",
		    "CTRL",
		    "RCTRL",
		    "LWIN",
		    "RWIN",
		    "APP",

		    // 88-91: arrows, 92-103: function keys
		    "UPARROW",
		    "LEFTARROW",
		    "DOWNARROW",
		    "RIGHTARROW",
		    "F1",
		    "F2",
		    "F3",
		    "F4",
		    "F5",
		    "F6",
		    "F7",
		    "F8",
		    "F9",
		    "F10",
		    "F11",
		    "F12",

		    // 104-106: lock toggles, 107-113: mouse
		    "CAPSLOCKTOGGLE",
		    "NUMLOCKTOGGLE",
		    "SCROLLLOCKTOGGLE",
		    "MOUSE1",
		    "MOUSE2",
		    "MOUSE3",
		    "MOUSE4",
		    "MOUSE5",
		    "MWHEELUP",
		    "MWHEELDOWN",
		};
		// clang-format on
		static_assert( sizeof( engine_names ) / sizeof( engine_names[ 0 ] ) ==
		                   static_cast< std::size_t >( key_last ) + 1,
		               "one name per code up to the mouse wheel" );

		// display names for codes whose engine name isn't readable as is; digits and letters are shown
		// upper case straight from the table.
		struct display_t {
			std::int32_t m_code;
			const char*  m_name;
		};

		// clang-format off
		constexpr display_t display_names[]{
		    { 37, "Numpad 0" },    { 38, "Numpad 1" },    { 39, "Numpad 2" },     { 40, "Numpad 3" },
		    { 41, "Numpad 4" },    { 42, "Numpad 5" },    { 43, "Numpad 6" },     { 44, "Numpad 7" },
		    { 45, "Numpad 8" },    { 46, "Numpad 9" },    { 47, "Numpad /" },     { 48, "Numpad *" },
		    { 49, "Numpad -" },    { 50, "Numpad +" },    { 51, "Numpad Enter" }, { 52, "Numpad ." },
		    { 55, ";" },           { 64, "Enter" },       { 65, "Space" },        { 66, "Backspace" },
		    { 67, "Tab" },         { 68, "Caps Lock" },   { 69, "Num Lock" },     { 70, "Escape" },
		    { 71, "Scroll Lock" }, { 72, "Insert" },      { 73, "Delete" },       { 74, "Home" },
		    { 75, "End" },         { 76, "Page Up" },     { 77, "Page Down" },    { 78, "Pause" },
		    { 79, "Shift" },       { 80, "Right Shift" }, { 81, "Alt" },          { 82, "Right Alt" },
		    { 83, "Ctrl" },        { 84, "Right Ctrl" },  { 85, "Windows" },      { 86, "Right Windows" },
		    { 87, "Menu" },        { 88, "Up" },          { 89, "Left" },         { 90, "Down" },
		    { 91, "Right" },       { 104, "Caps Lock" },  { 105, "Num Lock" },    { 106, "Scroll Lock" },
		    { 107, "Mouse 1" },    { 108, "Mouse 2" },    { 109, "Mouse 3" },     { 110, "Mouse 4" },
		    { 111, "Mouse 5" },    { 112, "Wheel Up" },   { 113, "Wheel Down" },
		};
		// clang-format on

		// the digits and letters come first. the first byte of a Latin letter's UTF-8 is below 0xCC.
		constexpr std::int32_t last_letter{ 36 };

		bool latin( const char* label ) noexcept {
			return static_cast< unsigned char >( label[ 0 ] ) < 0xCC;
		}

		// the keys that type a sign, which the layouts have in other places: [ to =.
		constexpr std::int32_t first_sign{ 53 };
		constexpr std::int32_t last_sign{ 63 };

		constexpr const char* upper_names[]{ "0", "1", "2", "3", "4", "5", "6", "7", "8", "9", "A", "B",
		                                     "C", "D", "E", "F", "G", "H", "I", "J", "K", "L", "M", "N",
		                                     "O", "P", "Q", "R", "S", "T", "U", "V", "W", "X", "Y", "Z" };

		// RmlUi's KeyIdentifier values (Input.h of the vendored 6.3, a stable enum) to engine codes.
		struct ui_key_t {
			std::int32_t m_identifier;
			std::int32_t m_code;
		};

		// clang-format off
		constexpr ui_key_t ui_keys[]{
		    { 1, 65 },  // space
		    { 38, 55 },  { 39, 63 },  { 40, 58 },  { 41, 62 },  { 42, 59 },  { 43, 60 },
		    { 44, 57 },  { 45, 53 },  { 46, 61 },  { 47, 54 },  { 48, 56 },               // punctuation
		    { 61, 51 },  { 62, 48 },  { 63, 50 },  { 65, 49 },  { 66, 52 },  { 67, 47 },  // keypad operators
		    { 69, 66 },  { 70, 67 },  { 72, 64 },  { 73, 78 },  { 74, 68 },  { 81, 70 },  // backspace .. escape
		    { 86, 76 },  { 87, 77 },  { 88, 75 },  { 89, 74 },  { 90, 89 },  { 91, 88 },
		    { 92, 91 },  { 93, 90 },                                          // navigation
		    { 98, 72 },  { 99, 73 },  { 101, 85 }, { 102, 86 }, { 103, 87 },  // insert .. menu
		    { 131, 69 }, { 132, 71 }, { 138, 79 }, { 139, 80 }, { 140, 83 }, { 141, 84 },
		    { 142, 81 }, { 143, 82 },  // locks, modifiers
		};
		// clang-format on
	}

	// -- codes and names --

	const char* engine_key_name( std::int32_t code ) noexcept {
		if( code <= key_none || code > key_last )
			return nullptr;

		return engine_names[ code ];
	}

	const char* key_display_name( std::int32_t code ) noexcept {
		if( code == key_none )
			return "Not bound";

		if( code < key_none || code > key_last )
			return nullptr;

		// as the player's keyboard says it. one with another alphabet says the Latin letters too.
		const bool        letter = code <= last_letter;
		const char* const typed  = letter || ( code >= first_sign && code <= last_sign ) ? keyboard_label( code )
		                                                                                 : nullptr;
		if( typed && ( !letter || latin( typed ) ) )
			return typed;

		if( letter )
			return upper_names[ code - 1 ];

		// the ones with a name of their own.
		for( const display_t& display : display_names ) {
			if( display.m_code == code )
				return display.m_name;
		}

		// the punctuation keys read fine as the engine names them.
		return engine_names[ code ];
	}

	std::int32_t key_from_ui( std::int32_t key_identifier ) noexcept {
		// digits (2-11), letters (12-37), keypad digits (51-60) and F1-F12 (107-118) are runs in both
		// enums.
		if( key_identifier >= 2 && key_identifier <= 11 )
			return key_identifier - 1;

		if( key_identifier >= 12 && key_identifier <= 37 )
			return key_identifier - 1;

		if( key_identifier >= 51 && key_identifier <= 60 )
			return key_identifier - 14;

		if( key_identifier >= 107 && key_identifier <= 118 )
			return key_identifier - 15;

		// the rest one by one.
		for( const ui_key_t& key : ui_keys ) {
			if( key.m_identifier == key_identifier )
				return key.m_code;
		}

		return key_none;
	}

	std::int32_t key_from_mouse_button( std::int32_t button ) noexcept {
		return button >= 0 && button <= 4 ? key_mouse_1 + button : key_none;
	}

	std::int32_t key_from_capture( const char* const* arguments, std::size_t count ) noexcept {
		std::int32_t key{ };
		std::int32_t button{ -1 };
		std::int32_t wheel{ };
		argument_number( arguments, count, key, 0 );
		argument_number( arguments, count, button, 1 );
		argument_number( arguments, count, wheel, 2 );

		if( wheel != 0 )
			return wheel < 0 ? key_wheel_up : key_wheel_down;

		if( button >= 0 )
			return key_from_mouse_button( button );

		return typed_key( key_from_ui( key ) );
	}

	std::int32_t key_named( const char* name ) noexcept {
		for( std::int32_t code = 1; name && code <= key_last; ++code ) {
			if( equal_without_case( name, engine_names[ code ] ) )
				return code;
		}

		return key_none;
	}

	// -- bind strings --

	bool bind_has( const char* bind, const char* command ) noexcept {
		if( !bind || !command || !command[ 0 ] )
			return false;

		const std::size_t length = std::strlen( command );
		const char*       part   = bind;

		while( *part ) {
			// the part's ends, without spaces.
			while( *part == ' ' || *part == '\t' )
				++part;

			const char* end = part;
			while( *end && *end != ';' )
				++end;

			const char* last = end;
			while( last > part && ( last[ -1 ] == ' ' || last[ -1 ] == '\t' ) )
				--last;

			const auto size = static_cast< std::size_t >( last - part );
			if( size == length && std::strncmp( part, command, length ) == 0 )
				return true;

			part = *end ? end + 1 : end;
		}

		return false;
	}

	std::string bind_without( const char* bind, const char* command ) {
		std::string result;
		for( const std::string& part : bind_parts( bind ) ) {
			if( part == command )
				continue;

			if( !result.empty( ) )
				result += "; ";

			result += part;
		}

		return result;
	}

	std::vector< std::string > bind_parts( const char* bind ) {
		std::vector< std::string > parts;
		const std::string          text = bind ? bind : "";
		std::size_t                start{ };

		while( start <= text.size( ) ) {
			std::size_t end = text.find( ';', start );
			if( end == std::string::npos )
				end = text.size( );

			std::string part = trim( text.substr( start, end - start ) );
			if( !part.empty( ) )
				parts.push_back( std::move( part ) );

			start = end + 1;
		}

		return parts;
	}
}

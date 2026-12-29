#include "settings_keys.h"

#include "keyboard.h"
#include "screen_input.h"
#include "text.h"

#include <cstddef>
#include <string_view>
#include <utility>

// the engine's keys: their codes, their names, and the bind strings they run.
namespace p2sr::settings {
	namespace {
		// the engine's button names, indexed by code: the pointer table in Portal 2's inputsystem.dll (read
		// from the shipped binary; the order is also the public SDK's ButtonCode_t).
		// clang-format off
		constexpr const char* engine_names[]{
		    "",

		    // 1-10: digits, 11-36: letters.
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

		    // 37-52: keypad.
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

		    // 53-63: punctuation.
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

		    // 64-87: editing and modifiers.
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

		    // 88-91: arrows, 92-103: function keys.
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

		    // 104-106: lock toggles, 107-113: mouse.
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
		    { sdk::KEY_PAD_0, "Numpad 0" },           { sdk::KEY_PAD_1, "Numpad 1" },         { sdk::KEY_PAD_2, "Numpad 2" },
		    { sdk::KEY_PAD_3, "Numpad 3" },           { sdk::KEY_PAD_4, "Numpad 4" },         { sdk::KEY_PAD_5, "Numpad 5" },
		    { sdk::KEY_PAD_6, "Numpad 6" },           { sdk::KEY_PAD_7, "Numpad 7" },         { sdk::KEY_PAD_8, "Numpad 8" },
		    { sdk::KEY_PAD_9, "Numpad 9" },           { sdk::KEY_PAD_DIVIDE, "Numpad /" },    { sdk::KEY_PAD_MULTIPLY, "Numpad *" },
		    { sdk::KEY_PAD_MINUS, "Numpad -" },       { sdk::KEY_PAD_PLUS, "Numpad +" },      { sdk::KEY_PAD_ENTER, "Numpad Enter" },
		    { sdk::KEY_PAD_DECIMAL, "Numpad ." },     { sdk::KEY_SEMICOLON, ";" },            { sdk::KEY_ENTER, "Enter" },
		    { sdk::KEY_SPACE, "Space" },              { sdk::KEY_BACKSPACE, "Backspace" },    { sdk::KEY_TAB, "Tab" },
		    { sdk::KEY_CAPSLOCK, "Caps Lock" },       { sdk::KEY_NUMLOCK, "Num Lock" },       { sdk::KEY_ESCAPE, "Escape" },
		    { sdk::KEY_SCROLLLOCK, "Scroll Lock" },   { sdk::KEY_INSERT, "Insert" },          { sdk::KEY_DELETE, "Delete" },
		    { sdk::KEY_HOME, "Home" },                { sdk::KEY_END, "End" },                { sdk::KEY_PAGEUP, "Page Up" },
		    { sdk::KEY_PAGEDOWN, "Page Down" },       { sdk::KEY_BREAK, "Pause" },            { sdk::KEY_LSHIFT, "Shift" },
		    { sdk::KEY_RSHIFT, "Right Shift" },       { sdk::KEY_LALT, "Alt" },               { sdk::KEY_RALT, "Right Alt" },
		    { sdk::KEY_LCONTROL, "Ctrl" },            { sdk::KEY_RCONTROL, "Right Ctrl" },    { sdk::KEY_LWIN, "Windows" },
		    { sdk::KEY_RWIN, "Right Windows" },       { sdk::KEY_APP, "Menu" },               { sdk::KEY_UP, "Up" },
		    { sdk::KEY_LEFT, "Left" },                { sdk::KEY_DOWN, "Down" },              { sdk::KEY_RIGHT, "Right" },
		    { sdk::KEY_CAPSLOCKTOGGLE, "Caps Lock" }, { sdk::KEY_NUMLOCKTOGGLE, "Num Lock" }, { sdk::KEY_SCROLLLOCKTOGGLE, "Scroll Lock" },
		    { sdk::MOUSE_LEFT, "Mouse 1" },           { sdk::MOUSE_RIGHT, "Mouse 2" },        { sdk::MOUSE_MIDDLE, "Mouse 3" },
		    { sdk::MOUSE_4, "Mouse 4" },              { sdk::MOUSE_5, "Mouse 5" },            { sdk::MOUSE_WHEEL_UP, "Wheel Up" },
		    { sdk::MOUSE_WHEEL_DOWN, "Wheel Down" },
		};
		// clang-format on

		// the first byte of a Latin letter's UTF-8 is below 0xCC.
		bool latin( const char* label ) noexcept {
			return static_cast< unsigned char >( label[ 0 ] ) < 0xCC;
		}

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
		    { 1, sdk::KEY_SPACE },      { 38, sdk::KEY_SEMICOLON },    { 39, sdk::KEY_EQUAL },
		    { 40, sdk::KEY_COMMA },     { 41, sdk::KEY_MINUS },        { 42, sdk::KEY_PERIOD },
		    { 43, sdk::KEY_SLASH },     { 44, sdk::KEY_BACKQUOTE },    { 45, sdk::KEY_LBRACKET },
		    { 46, sdk::KEY_BACKSLASH }, { 47, sdk::KEY_RBRACKET },     { 48, sdk::KEY_APOSTROPHE },
		    { 61, sdk::KEY_PAD_ENTER }, { 62, sdk::KEY_PAD_MULTIPLY }, { 63, sdk::KEY_PAD_PLUS },
		    { 65, sdk::KEY_PAD_MINUS }, { 66, sdk::KEY_PAD_DECIMAL },  { 67, sdk::KEY_PAD_DIVIDE },
		    { 69, sdk::KEY_BACKSPACE }, { 70, sdk::KEY_TAB },          { 72, sdk::KEY_ENTER },
		    { 73, sdk::KEY_BREAK },     { 74, sdk::KEY_CAPSLOCK },     { 81, sdk::KEY_ESCAPE },
		    { 86, sdk::KEY_PAGEUP },    { 87, sdk::KEY_PAGEDOWN },     { 88, sdk::KEY_END },
		    { 89, sdk::KEY_HOME },      { 90, sdk::KEY_LEFT },         { 91, sdk::KEY_UP },
		    { 92, sdk::KEY_RIGHT },     { 93, sdk::KEY_DOWN },         { 98, sdk::KEY_INSERT },
		    { 99, sdk::KEY_DELETE },    { 101, sdk::KEY_LWIN },        { 102, sdk::KEY_RWIN },
		    { 103, sdk::KEY_APP },      { 131, sdk::KEY_NUMLOCK },     { 132, sdk::KEY_SCROLLLOCK },
		    { 138, sdk::KEY_LSHIFT },   { 139, sdk::KEY_RSHIFT },      { 140, sdk::KEY_LCONTROL },
		    { 141, sdk::KEY_RCONTROL }, { 142, sdk::KEY_LALT },        { 143, sdk::KEY_RALT },
		};
		// clang-format on
	}

	// -- codes and names --

	const char* engine_key_name( std::int32_t code ) noexcept {
		if( code <= sdk::KEY_NONE || code > key_last )
			return nullptr;

		return engine_names[ code ];
	}

	const char* key_display_name( std::int32_t code ) noexcept {
		if( code == sdk::KEY_NONE )
			return "Not bound";

		if( code < sdk::KEY_NONE || code > key_last )
			return nullptr;

		// as the player's keyboard says it. one with another alphabet says the Latin letters too.
		const bool        letter = code <= sdk::KEY_Z;
		const bool        sign   = code >= sdk::KEY_LBRACKET && code <= sdk::KEY_EQUAL;
		const char* const typed  = letter || sign ? keyboard_label( code ) : nullptr;
		if( typed && ( !letter || latin( typed ) ) )
			return typed;

		if( letter )
			return upper_names[ code - sdk::KEY_0 ];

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
			return sdk::KEY_0 + key_identifier - 2;

		if( key_identifier >= 12 && key_identifier <= 37 )
			return sdk::KEY_A + key_identifier - 12;

		if( key_identifier >= 51 && key_identifier <= 60 )
			return sdk::KEY_PAD_0 + key_identifier - 51;

		if( key_identifier >= 107 && key_identifier <= 118 )
			return sdk::KEY_F1 + key_identifier - 107;

		// the rest one by one.
		for( const ui_key_t& key : ui_keys ) {
			if( key.m_identifier == key_identifier )
				return key.m_code;
		}

		return sdk::KEY_NONE;
	}

	std::int32_t key_from_mouse_button( std::int32_t button ) noexcept {
		return button >= 0 && button <= 4 ? sdk::MOUSE_LEFT + button : sdk::KEY_NONE;
	}

	std::int32_t key_from_capture( const char* const* arguments, std::size_t count ) noexcept {
		std::int32_t key{ };
		std::int32_t button{ -1 };
		std::int32_t wheel{ };
		argument_number( arguments, count, key, 0 );
		argument_number( arguments, count, button, 1 );
		argument_number( arguments, count, wheel, 2 );

		if( wheel != 0 )
			return wheel < 0 ? sdk::MOUSE_WHEEL_UP : sdk::MOUSE_WHEEL_DOWN;

		if( button >= 0 )
			return key_from_mouse_button( button );

		return typed_key( key_from_ui( key ) );
	}

	std::int32_t key_named( const char* name ) noexcept {
		for( std::int32_t code = 1; name && code <= key_last; ++code ) {
			if( equal_without_case( name, engine_names[ code ] ) )
				return code;
		}

		return sdk::KEY_NONE;
	}

	// -- bind strings --

	bool bind_has( const char* bind, const char* command ) noexcept {
		if( !bind || !command || !command[ 0 ] )
			return false;

		// each part between two semicolons, without the blanks around it.
		std::string_view rest{ bind };

		while( !rest.empty( ) ) {
			const std::size_t end = rest.find( ';' );
			if( trimmed( rest.substr( 0, end ), " \t" ) == command )
				return true;

			rest = end == std::string_view::npos ? std::string_view{ } : rest.substr( end + 1 );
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

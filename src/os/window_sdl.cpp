#include "window.h"

#include "address.h"

#include <cstring>

// SDL2's event layout, from its public, stable ABI (SDL_events.h): every
// event starts with a 32-bit type and timestamp; the fields used below sit at
// fixed offsets in each event kind.
namespace p2sr::os {
	namespace {
		constexpr std::uint32_t sdl_window_event      = 0x200;
		constexpr std::uint32_t sdl_key_down          = 0x300;
		constexpr std::uint32_t sdl_key_up            = 0x301;
		constexpr std::uint32_t sdl_text_input        = 0x303;
		constexpr std::uint32_t sdl_mouse_motion      = 0x400;
		constexpr std::uint32_t sdl_mouse_button_down = 0x401;
		constexpr std::uint32_t sdl_mouse_button_up   = 0x402;
		constexpr std::uint32_t sdl_mouse_wheel       = 0x403;

		constexpr std::uint8_t  sdl_window_focus_lost = 13;
		constexpr std::uint32_t sdl_wheel_flipped     = 1;

		// SDLK_* values for keys that aren't characters: the scancode with bit 30 set.
		constexpr std::int32_t sdl_scancode_key( std::int32_t scancode ) noexcept {
			return scancode | ( 1 << 30 );
		}

		std::uint32_t modifiers_from_sdl( std::uint16_t modifiers ) noexcept {
			std::uint32_t result{ };

			if( modifiers & 0x0003 )
				result |= modifier_shift;

			if( modifiers & 0x00C0 )
				result |= modifier_control;

			if( modifiers & 0x0300 )
				result |= modifier_alt;

			return result;
		}

		bool kind_used( std::uint32_t type ) noexcept {
			switch( type ) {
			case sdl_window_event:
			case sdl_key_down:
			case sdl_key_up:
			case sdl_text_input:
			case sdl_mouse_motion:
			case sdl_mouse_button_down:
			case sdl_mouse_button_up:
			case sdl_mouse_wheel:
				return true;
			default:
				return false;
			}
		}

		input_event_t blank( input_kind_t kind ) noexcept {
			input_event_t event{ };
			event.m_kind = kind;

			return event;
		}

		// the keys that type a sign, the number pad's and the locks.
		key_t sign_from_sdl( std::int32_t keycode ) noexcept {
			switch( keycode ) {
			case '-':
				return key_t::minus;
			case '=':
				return key_t::equals;
			case '[':
				return key_t::left_bracket;
			case ']':
				return key_t::right_bracket;
			case '\\':
				return key_t::backslash;
			case ';':
				return key_t::semicolon;
			case '\'':
				return key_t::apostrophe;
			case ',':
				return key_t::comma;
			case '.':
				return key_t::period;
			case '/':
				return key_t::slash;
			case sdl_scancode_key( 57 ):
				return key_t::caps_lock;
			case sdl_scancode_key( 71 ):
				return key_t::scroll_lock;
			case sdl_scancode_key( 72 ):
				return key_t::pause;
			case sdl_scancode_key( 83 ):
				return key_t::num_lock;
			case sdl_scancode_key( 84 ):
				return key_t::numpad_divide;
			case sdl_scancode_key( 85 ):
				return key_t::numpad_multiply;
			case sdl_scancode_key( 86 ):
				return key_t::numpad_subtract;
			case sdl_scancode_key( 87 ):
				return key_t::numpad_add;
			case sdl_scancode_key( 88 ):
				return key_t::numpad_enter;
			case sdl_scancode_key( 98 ):
				return key_t::numpad_0;
			case sdl_scancode_key( 99 ):
				return key_t::numpad_decimal;
			case sdl_scancode_key( 101 ):
				return key_t::menu;
			case sdl_scancode_key( 227 ):
				return key_t::left_windows;
			case sdl_scancode_key( 231 ):
				return key_t::right_windows;
			default:
				return key_t::unknown;
			}
		}

		// the digit or sign a US keyboard has at a place: scancodes 30 to 39 are its digits, 45 to 56 its signs.
		key_t key_at_place( std::int32_t scancode ) noexcept {
			constexpr char digits[]{ "1234567890" };
			constexpr char signs[]{ "-=[]\\\\;'`,./" };

			if( scancode >= 30 && scancode <= 39 )
				return key_from_sdl( digits[ scancode - 30 ] );
			if( scancode >= 45 && scancode <= 56 )
				return key_from_sdl( signs[ scancode - 45 ] );

			return key_t::unknown;
		}
	}

	key_t key_from_sdl( std::int32_t keycode ) noexcept {
		if( keycode >= 'a' && keycode <= 'z' )
			return static_cast< key_t >( static_cast< int >( key_t::a ) + ( keycode - 'a' ) );

		if( keycode >= '0' && keycode <= '9' )
			return static_cast< key_t >( static_cast< int >( key_t::digit_0 ) + ( keycode - '0' ) );

		if( keycode >= sdl_scancode_key( 58 ) && keycode <= sdl_scancode_key( 69 ) )
			return static_cast< key_t >( static_cast< int >( key_t::f1 ) + ( keycode - sdl_scancode_key( 58 ) ) );

		// the number pad's 1 to 9.
		if( keycode >= sdl_scancode_key( 89 ) && keycode <= sdl_scancode_key( 97 ) )
			return static_cast< key_t >( static_cast< int >( key_t::numpad_1 ) + ( keycode - sdl_scancode_key( 89 ) ) );

		switch( keycode ) {
		case 8:
			return key_t::backspace;
		case 9:
			return key_t::tab;
		case 13:
			return key_t::enter;
		case 27:
			return key_t::escape;
		case 32:
			return key_t::space;
		case 96:
			return key_t::grave;
		case 127:
			return key_t::delete_key;
		case sdl_scancode_key( 73 ):
			return key_t::insert;
		case sdl_scancode_key( 74 ):
			return key_t::home;
		case sdl_scancode_key( 75 ):
			return key_t::page_up;
		case sdl_scancode_key( 77 ):
			return key_t::end;
		case sdl_scancode_key( 78 ):
			return key_t::page_down;
		case sdl_scancode_key( 79 ):
			return key_t::right;
		case sdl_scancode_key( 80 ):
			return key_t::left;
		case sdl_scancode_key( 81 ):
			return key_t::down;
		case sdl_scancode_key( 82 ):
			return key_t::up;
		case sdl_scancode_key( 224 ):
			return key_t::control;
		case sdl_scancode_key( 225 ):
			return key_t::shift;
		case sdl_scancode_key( 226 ):
			return key_t::alt;
		case sdl_scancode_key( 228 ):
			return key_t::right_control;
		case sdl_scancode_key( 229 ):
			return key_t::right_shift;
		case sdl_scancode_key( 230 ):
			return key_t::right_alt;
		default:
			return sign_from_sdl( keycode );
		}
	}

	namespace {
		// how many bytes a UTF-8 character has, by its first one; 0 for a byte that
		// can't start one.
		std::size_t character_length( std::uint8_t lead ) noexcept {
			if( lead < 0x80 )
				return 1;

			if( ( lead >> 5 ) == 0x6 )
				return 2;

			if( ( lead >> 4 ) == 0xE )
				return 3;

			return ( lead >> 3 ) == 0x1E ? 4 : 0;
		}

		// an SDL text event's UTF-8 as one event per character, up to the first bad one.
		int decode_text( const std::uint8_t* text, input_event_t* events, int capacity ) noexcept {
			int count = 0;
			for( std::size_t index = 0; index < 32 && text[ index ] && count < capacity; ) {
				const std::uint8_t lead   = text[ index ];
				const std::size_t  length = character_length( lead );
				if( length == 0 || index + length > 32 )
					break;

				// the first byte's bits, then six of each one after it.
				std::uint32_t code_point = length == 1 ? lead : lead & ( 0x7F >> length );
				bool          valid      = true;

				for( std::size_t next = 1; next < length; ++next ) {
					const std::uint8_t part = text[ index + next ];
					valid                   = valid && ( part & 0xC0 ) == 0x80;
					code_point              = ( code_point << 6 ) | ( part & 0x3F );
				}

				if( !valid )
					break;

				input_event_t character = blank( input_kind_t::text );
				character.m_character   = code_point;
				events[ count++ ]       = character;
				index += length;
			}

			return count;
		}
	}

	int decode_sdl_event( const void* event, std::uint32_t window_id, input_event_t* events, int capacity ) noexcept {
		if( !event || !events || capacity <= 0 )
			return 0;

		const auto*   bytes = static_cast< const std::uint8_t* >( event );
		const Address fields{ event };

		const std::uint32_t type = fields.at< std::uint32_t >( 0 );
		if( !kind_used( type ) )
			return 0;

		// every kind used here keeps its window id at offset 8.
		if( window_id != 0 && fields.at< std::uint32_t >( 8 ) != window_id )
			return 0;

		switch( type ) {
		case sdl_window_event:
			if( bytes[ 12 ] != sdl_window_focus_lost )
				return 0;

			events[ 0 ] = blank( input_kind_t::focus_lost );
			return 1;

		case sdl_key_down:
		case sdl_key_up: {
			// state at 12, repeat at 13, keysym.scancode at 16, keysym.sym at 20, keysym.mod at 24.
			input_event_t key = blank( type == sdl_key_down ? input_kind_t::key_down : input_kind_t::key_up );
			key.m_key         = key_from_sdl( fields.at< std::int32_t >( 20 ) );
			key.m_modifiers   = modifiers_from_sdl( fields.at< std::uint16_t >( 24 ) );

			// a sign a US keyboard doesn't have counts as the key in its place, as the digits' on a French one.
			if( key.m_key == key_t::unknown )
				key.m_key = key_at_place( fields.at< std::int32_t >( 16 ) );

			events[ 0 ] = key;

			return 1;
		}

		case sdl_text_input:
			// 32 bytes of NUL-terminated UTF-8 at 12.
			return decode_text( bytes + 12, events, capacity );

		case sdl_mouse_motion: {
			// x at 20, y at 24.
			input_event_t motion = blank( input_kind_t::mouse_move );
			motion.m_x           = fields.at< std::int32_t >( 20 );
			motion.m_y           = fields.at< std::int32_t >( 24 );
			events[ 0 ]          = motion;

			return 1;
		}

		case sdl_mouse_button_down:
		case sdl_mouse_button_up: {
			// button at 16 (1 left, 2 middle, 3 right, 4 and 5 the side
			// buttons), x at 20, y at 24.
			const std::uint8_t button = bytes[ 16 ];
			if( button < 1 || button > 5 )
				return 0;

			constexpr std::int32_t buttons[]{ 0, 2, 1, 3, 4 };
			input_event_t          click = blank( type == sdl_mouse_button_down ? input_kind_t::mouse_down
			                                                                    : input_kind_t::mouse_up );
			click.m_button               = buttons[ button - 1 ];
			click.m_x                    = fields.at< std::int32_t >( 20 );
			click.m_y                    = fields.at< std::int32_t >( 24 );
			events[ 0 ]                  = click;

			return 1;
		}

		case sdl_mouse_wheel: {
			// y at 20 (positive away from the user), direction at 24.
			const std::int32_t notches = fields.at< std::int32_t >( 20 );
			if( notches == 0 )
				return 0;

			const bool    flipped = fields.at< std::uint32_t >( 24 ) == sdl_wheel_flipped;
			input_event_t wheel   = blank( input_kind_t::mouse_wheel );
			wheel.m_wheel         = static_cast< float >( flipped ? -notches : notches );
			events[ 0 ]           = wheel;

			return 1;
		}

		default:
			return 0;
		}
	}
}

#include "keyboard_layout.h"

#include <dlfcn.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <iterator>

// the keyboard layout as the game's own SDL2 has it.
namespace p2sr::os {
	namespace {
		using key_from_scancode_fn_t = std::int32_t ( * )( std::int32_t scancode );

		struct sdl_place_t {
			std::uint8_t m_place;
			std::uint8_t m_scancode;  // SDL_Scancode, which counts places too
			char         m_us;        // what a US keyboard types there; 0 for its missing key
		};

		// clang-format off
		constexpr sdl_place_t sdl_places[]{
		    { 0x29, 53, '`' }, { 0x02, 30, '1' }, { 0x03, 31, '2' }, { 0x04, 32, '3' }, { 0x05, 33, '4' },
		    { 0x06, 34, '5' }, { 0x07, 35, '6' }, { 0x08, 36, '7' }, { 0x09, 37, '8' }, { 0x0A, 38, '9' },
		    { 0x0B, 39, '0' }, { 0x0C, 45, '-' }, { 0x0D, 46, '=' },
		    { 0x10, 20, 'q' }, { 0x11, 26, 'w' }, { 0x12, 8, 'e' }, { 0x13, 21, 'r' }, { 0x14, 23, 't' },
		    { 0x15, 28, 'y' }, { 0x16, 24, 'u' }, { 0x17, 12, 'i' }, { 0x18, 18, 'o' }, { 0x19, 19, 'p' },
		    { 0x1A, 47, '[' }, { 0x1B, 48, ']' }, { 0x2B, 49, '\\' },
		    { 0x1E, 4, 'a' }, { 0x1F, 22, 's' }, { 0x20, 7, 'd' }, { 0x21, 9, 'f' }, { 0x22, 10, 'g' },
		    { 0x23, 11, 'h' }, { 0x24, 13, 'j' }, { 0x25, 14, 'k' }, { 0x26, 15, 'l' }, { 0x27, 51, ';' },
		    { 0x28, 52, '\'' },
		    { 0x56, 100, 0 }, { 0x2C, 29, 'z' }, { 0x2D, 27, 'x' }, { 0x2E, 6, 'c' }, { 0x2F, 25, 'v' },
		    { 0x30, 5, 'b' }, { 0x31, 17, 'n' }, { 0x32, 16, 'm' }, { 0x33, 54, ',' }, { 0x34, 55, '.' },
		    { 0x35, 56, '/' },
		};
		// clang-format on
		static_assert( std::size( sdl_places ) == typing_place_count );

		// the US place that types a key; 0 for a key a US keyboard doesn't have.
		std::uint8_t us_place( std::int32_t key ) noexcept {
			for( const sdl_place_t& place : sdl_places ) {
				if( place.m_us != 0 && place.m_us == key )
					return place.m_place;
			}

			return 0;
		}

		// the layout's letters are Latin: U+0020 to U+07FF as UTF-8, in capitals.
		void write_label( std::int32_t key, char ( &label )[ 8 ] ) noexcept {
			if( key < 0x20 || key >= 0x800 )
				return;

			const bool letter = ( key >= 'a' && key <= 'z' ) || ( key >= 0xE0 && key <= 0xFE && key != 0xF7 );
			const int  upper  = letter ? key - 0x20 : key;

			if( upper < 0x80 )
				std::snprintf( label, sizeof( label ), "%c", upper );
			else
				std::snprintf( label, sizeof( label ), "%c%c", 0xC0 | ( upper >> 6 ), 0x80 | ( upper & 0x3F ) );
		}
	}

	std::size_t keyboard_layout( layout_key_t* keys, std::size_t size ) noexcept {
		void* const library = dlopen( "libSDL2-2.0.so.0", RTLD_NOW | RTLD_NOLOAD );
		if( !library )
			return 0;

		const auto key_from_scancode =
		    reinterpret_cast< key_from_scancode_fn_t >( dlsym( library, "SDL_GetKeyFromScancode" ) );
		if( !key_from_scancode )
			return 0;

		const std::size_t count = std::min( size, typing_place_count );

		for( std::size_t index = 0; index < count; ++index ) {
			const sdl_place_t& place = sdl_places[ index ];
			const std::int32_t typed = key_from_scancode( place.m_scancode );
			layout_key_t&      key   = keys[ index ];

			// a key a US keyboard doesn't have counts as the one in its place.
			const std::uint8_t us = us_place( typed );

			key              = { };
			key.m_place      = place.m_place;
			key.m_backquote  = typed == '`';
			key.m_game_place = us != 0 || place.m_us == 0 ? us : place.m_place;
			write_label( typed, key.m_label );
		}

		return count;
	}
}

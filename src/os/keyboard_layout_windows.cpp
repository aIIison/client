#include "keyboard_layout.h"

#include "text_windows.h"

#include <Windows.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <iterator>
#include <string>

// the keyboard layout through the virtual keys: a layout gives each place one, and the game follows them.
namespace p2sr::os {
	namespace {
		struct us_key_t {
			std::uint8_t m_place;
			std::uint8_t m_virtual_key;
		};

		// clang-format off
		// the virtual keys of a US keyboard's places, in the order the game goes through them. its ` key stays where
		// it is unless another key is put there.
		constexpr us_key_t us_keys[]{
		    { 0x02, '1' }, { 0x03, '2' }, { 0x04, '3' }, { 0x05, '4' }, { 0x06, '5' }, { 0x07, '6' },
		    { 0x08, '7' }, { 0x09, '8' }, { 0x0A, '9' }, { 0x0B, '0' }, { 0x0C, VK_OEM_MINUS }, { 0x0D, VK_OEM_PLUS },
		    { 0x10, 'Q' }, { 0x11, 'W' }, { 0x12, 'E' }, { 0x13, 'R' }, { 0x14, 'T' }, { 0x15, 'Y' },
		    { 0x16, 'U' }, { 0x17, 'I' }, { 0x18, 'O' }, { 0x19, 'P' }, { 0x1A, VK_OEM_4 }, { 0x1B, VK_OEM_6 },
		    { 0x1E, 'A' }, { 0x1F, 'S' }, { 0x20, 'D' }, { 0x21, 'F' }, { 0x22, 'G' }, { 0x23, 'H' },
		    { 0x24, 'J' }, { 0x25, 'K' }, { 0x26, 'L' }, { 0x27, VK_OEM_1 }, { 0x28, VK_OEM_7 }, { 0x2B, VK_OEM_5 },
		    { 0x2C, 'Z' }, { 0x2D, 'X' }, { 0x2E, 'C' }, { 0x2F, 'V' }, { 0x30, 'B' }, { 0x31, 'N' },
		    { 0x32, 'M' }, { 0x33, VK_OEM_COMMA }, { 0x34, VK_OEM_PERIOD }, { 0x35, VK_OEM_2 },
		};
		// clang-format on

		constexpr std::uint8_t backquote_place{ 0x29 };

		using places_t = std::array< std::uint8_t, 0x80 >;

		// for each place, the US place the game takes it for, as the game works it out.
		places_t game_places( HKL layout ) noexcept {
			places_t places{ };

			// a US keyboard has every one but the extra key.
			for( const std::uint8_t place : typing_places )
				places[ place ] = place == 0x56 ? std::uint8_t{ } : place;

			// a key goes where the layout has its virtual key.
			for( const us_key_t& key : us_keys ) {
				const UINT place = MapVirtualKeyExW( key.m_virtual_key, MAPVK_VK_TO_VSC, layout ) & 0x7F;

				if( place != 0 )
					places[ place ] = key.m_place;
			}

			return places;
		}

		// what a place types, in capitals.
		std::string label_of( std::uint8_t place, HKL layout ) {
			const UINT virtual_key = MapVirtualKeyExW( place, MAPVK_VSC_TO_VK, layout );

			// a French keyboard types its digits with Shift, but they are what the game calls the keys.
			if( virtual_key >= '0' && virtual_key <= '9' )
				return std::string( 1, static_cast< char >( virtual_key ) );

			// the top bit marks an accent that waits for the next key.
			wchar_t character = static_cast< wchar_t >( MapVirtualKeyExW( virtual_key, MAPVK_VK_TO_CHAR, layout ) );
			if( character < 0x20 )
				return { };

			CharUpperBuffW( &character, 1 );

			return to_utf8( &character, 1 );
		}
	}

	std::size_t keyboard_layout( layout_key_t* keys, std::size_t size ) noexcept {
		const HKL         layout = GetKeyboardLayout( 0 );
		const places_t    game   = game_places( layout );
		const std::size_t count  = std::min( size, typing_place_count );

		for( std::size_t index = 0; index < count; ++index ) {
			const std::uint8_t place = typing_places[ index ];
			layout_key_t&      key   = keys[ index ];

			key              = { };
			key.m_place      = place;
			key.m_game_place = game[ place ];

			// the UI goes by the virtual keys as the game does, which has no place for this one.
			const bool backquote = MapVirtualKeyExW( place, MAPVK_VSC_TO_VK, layout ) == VK_OEM_3;
			key.m_ui_place       = backquote ? backquote_place : key.m_game_place;
			std::snprintf( key.m_label, sizeof( key.m_label ), "%s", label_of( place, layout ).c_str( ) );
		}

		return count;
	}
}

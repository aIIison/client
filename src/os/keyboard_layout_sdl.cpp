#include "keyboard_layout_sdl.h"

#include <algorithm>
#include <cstdio>
#include <iterator>

namespace p2sr::os {
	namespace {
		struct sdl_place_t {
			std::uint8_t m_place;
			std::uint8_t m_scancode;
			char         m_us;  // what a US keyboard types there; 0 for the key it doesn't have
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

		constexpr std::size_t no_key{ typing_place_count };

		bool digit( std::int32_t key ) noexcept {
			return key >= '0' && key <= '9';
		}

		bool letter( std::int32_t key ) noexcept {
			return key >= 'a' && key <= 'z';
		}

		// which US key types this; no_key for one a US keyboard doesn't have.
		std::size_t us_key( std::int32_t typed ) noexcept {
			for( std::size_t index = 0; index < typing_place_count; ++index ) {
				if( typed != 0 && sdl_places[ index ].m_us == typed )
					return index;
			}

			return no_key;
		}

		// hands out the US keys, each to one place.
		struct us_keys_t {
			std::uint8_t* m_places;
			bool          m_taken[ typing_place_count ]{ };

			// the first to ask has it. the game has no key for the one a US keyboard doesn't have.
			void give( std::size_t index, std::size_t key ) noexcept {
				if( key == no_key || m_taken[ key ] || m_places[ index ] != 0 )
					return;

				if( sdl_places[ index ].m_us == 0 || sdl_places[ key ].m_us == 0 )
					return;

				m_taken[ key ]    = true;
				m_places[ index ] = sdl_places[ key ].m_place;
			}

			void give_any( std::size_t index ) noexcept {
				for( std::size_t key = 0; key < typing_place_count && m_places[ index ] == 0; ++key )
					give( index, key );
			}
		};

		// what a US keyboard types with the key of a place; 0 for none.
		char us_character( std::uint8_t place ) noexcept {
			for( const sdl_place_t& known : sdl_places ) {
				if( place != 0 && known.m_place == place )
					return known.m_us;
			}

			return 0;
		}

		// the layouts' letters are Latin: U+0020 to U+07FF as UTF-8, in capitals.
		void write_label( std::int32_t key, char ( &label )[ 8 ] ) noexcept {
			if( key < 0x20 || key >= 0x800 )
				return;

			const bool accented = key >= 0xE0 && key <= 0xFE && key != 0xF7;
			const int  upper    = letter( key ) || accented ? key - 0x20 : key;

			if( upper < 0x80 )
				std::snprintf( label, sizeof( label ), "%c", upper );
			else
				std::snprintf( label, sizeof( label ), "%c%c", 0xC0 | ( upper >> 6 ), 0x80 | ( upper & 0x3F ) );
		}
	}

	sdl_layout_t read_sdl_layout( key_from_scancode_fn_t key_from_scancode ) noexcept {
		sdl_layout_t layout{ };
		us_keys_t    keys{ layout.m_ui_places };

		for( std::size_t index = 0; index < typing_place_count; ++index )
			layout.m_typed[ index ] = key_from_scancode( sdl_places[ index ].m_scancode );

		// a letter or digit is the key that types it.
		for( std::size_t index = 0; index < typing_place_count; ++index ) {
			if( letter( layout.m_typed[ index ] ) || digit( layout.m_typed[ index ] ) )
				keys.give( index, us_key( layout.m_typed[ index ] ) );
		}

		// a French keyboard types its digits with Shift.
		for( std::size_t index = 0; index < typing_place_count; ++index ) {
			if( digit( sdl_places[ index ].m_us ) )
				keys.give( index, index );
		}

		// then the signs a US keyboard has too.
		for( std::size_t index = 0; index < typing_place_count; ++index )
			keys.give( index, us_key( layout.m_typed[ index ] ) );

		// the others are the key in their place, or one that is left.
		for( std::size_t index = 0; index < typing_place_count; ++index )
			keys.give( index, index );
		for( std::size_t index = 0; index < typing_place_count; ++index )
			keys.give_any( index );

		return layout;
	}

	std::size_t layout_keys( const sdl_layout_t& layout, layout_key_t* keys, std::size_t size ) noexcept {
		const std::size_t count = std::min( size, typing_place_count );

		for( std::size_t index = 0; index < count; ++index ) {
			const sdl_place_t& place = sdl_places[ index ];
			const char         named = us_character( layout.m_ui_places[ index ] );
			layout_key_t&      key   = keys[ index ];

			// the game goes by the place alone.
			key              = { };
			key.m_place      = place.m_place;
			key.m_game_place = place.m_us != 0 ? place.m_place : std::uint8_t{ };
			key.m_ui_place   = layout.m_ui_places[ index ];

			// SDL doesn't say which accent waits for the next key: such a key has its US name.
			write_label( digit( named ) ? named : layout.m_typed[ index ], key.m_label );
			if( !key.m_label[ 0 ] )
				write_label( place.m_us, key.m_label );
		}

		return count;
	}

	key_t key_from_press( const sdl_layout_t& layout, std::int32_t scancode, std::int32_t keycode ) noexcept {
		std::size_t index = 0;
		while( index < typing_place_count && sdl_places[ index ].m_scancode != scancode )
			++index;

		// not one that types something.
		if( index == typing_place_count )
			return key_from_sdl( keycode );

		if( layout.m_typed[ index ] == keycode )
			return key_from_sdl( us_character( layout.m_ui_places[ index ] ) );

		const key_t typed = key_from_sdl( keycode );

		return typed != key_t::unknown ? typed : key_from_sdl( sdl_places[ index ].m_us );
	}
}

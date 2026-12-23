// the player's keyboard: the engine's keys in their places, with the layout's names.
#include "keyboard.h"

#include "settings_keys.h"
#include "text.h"

#include <algorithm>

namespace p2sr::settings {
	namespace {
		constexpr std::int32_t backquote{ 57 };

		// clang-format off
		// the engine's codes of a US keyboard's keys, in the order of os::typing_places.
		constexpr std::uint8_t us_codes[]{
		    backquote, 2, 3, 4, 5, 6, 7, 8, 9, 10, 1, 62, 63,  // ` 1 to =
		    27, 33, 15, 28, 30, 35, 31, 19, 25, 26, 53, 54, 61,  // Q to backslash
		    11, 29, 14, 16, 17, 18, 20, 21, 22, 55, 56,          // A to '
		    0, 36, 34, 13, 32, 12, 24, 23, 58, 59, 60,           // no key, then Z to /
		};
		// clang-format on
		static_assert( sizeof( us_codes ) == os::typing_place_count );

		// the last letter or digit; the signs follow. the engine's name for ; is a word.
		constexpr std::int32_t last_letter{ 36 };
		constexpr std::int32_t semicolon{ 55 };

		std::vector< keyboard_key_t > us_keyboard( ) {
			std::vector< keyboard_key_t > keys;

			for( const std::uint8_t code : us_codes ) {
				keyboard_key_t key{ };
				key.m_code      = code;
				key.m_backquote = code == backquote;

				if( code == semicolon )
					copy_text( key.m_label, ";" );
				else if( code > last_letter )
					copy_text( key.m_label, engine_key_name( code ) );
				else if( code != key_none )
					copy_text( key.m_label, key_display_name( code ) );

				keys.push_back( key );
			}

			return keys;
		}

		// the keys now, and whether they are the player's layout.
		struct keyboard_t {
			std::vector< keyboard_key_t > m_keys{ us_keyboard( ) };
			bool                          m_known{ };
		};

		keyboard_t& current( ) noexcept {
			static keyboard_t keyboard;
			return keyboard;
		}

		// the engine's code of the key a US keyboard has at a place.
		std::int32_t us_code( std::uint8_t place ) noexcept {
			for( std::size_t index = 0; index < os::typing_place_count; ++index ) {
				if( os::typing_places[ index ] == place )
					return us_codes[ index ];
			}

			return key_none;
		}
	}

	const std::vector< keyboard_key_t >& keyboard( ) noexcept {
		return current( ).m_keys;
	}

	void set_keyboard( const os::layout_key_t* keys, std::size_t count ) {
		keyboard_t& now = current( );
		now             = { };

		// a layout that names every place.
		if( !keys || count != os::typing_place_count )
			return;

		now.m_known = true;

		for( std::size_t index = 0; index < count; ++index ) {
			keyboard_key_t& key = now.m_keys[ index ];

			key.m_code      = us_code( keys[ index ].m_game_place );
			key.m_backquote = keys[ index ].m_backquote;
			copy_text( key.m_label, keys[ index ].m_label );
		}
	}

	const char* keyboard_label( std::int32_t code ) noexcept {
		if( !current( ).m_known || code == key_none )
			return nullptr;

		// a layout can have the game take two keys for one. the one it moved there counts first.
		const char* label{ };

		for( std::size_t index = 0; index < keyboard( ).size( ); ++index ) {
			const keyboard_key_t& key = keyboard( )[ index ];
			if( key.m_code != code || !key.m_label[ 0 ] )
				continue;

			label = key.m_label;
			if( us_codes[ index ] != code )
				break;
		}

		return label;
	}

	std::int32_t typed_key( std::int32_t code ) noexcept {
		if( code != backquote )
			return code;

		std::int32_t typed{ code };

		for( const keyboard_key_t& key : keyboard( ) ) {
			if( key.m_code == backquote )
				return backquote;
			if( key.m_backquote && key.m_code != key_none )
				typed = key.m_code;
		}

		return typed;
	}
}

#include "keyboard.h"

#include "settings_keys.h"
#include "text.h"

#include <algorithm>

// the player's keyboard: the engine's keys in their places, with the layout's names.
namespace p2sr::settings {
	namespace {
		// clang-format off
		// the engine's codes of a US keyboard's keys, in the order of os::typing_places.
		constexpr std::uint8_t us_codes[]{
		    // ` 1 to =
		    sdk::KEY_BACKQUOTE, sdk::KEY_1, sdk::KEY_2, sdk::KEY_3, sdk::KEY_4,
		    sdk::KEY_5, sdk::KEY_6, sdk::KEY_7, sdk::KEY_8, sdk::KEY_9,
		    sdk::KEY_0, sdk::KEY_MINUS, sdk::KEY_EQUAL,

		    // Q to backslash
		    sdk::KEY_Q, sdk::KEY_W, sdk::KEY_E, sdk::KEY_R, sdk::KEY_T,
		    sdk::KEY_Y, sdk::KEY_U, sdk::KEY_I, sdk::KEY_O, sdk::KEY_P,
		    sdk::KEY_LBRACKET, sdk::KEY_RBRACKET, sdk::KEY_BACKSLASH,

		    // A to '
		    sdk::KEY_A, sdk::KEY_S, sdk::KEY_D, sdk::KEY_F, sdk::KEY_G,
		    sdk::KEY_H, sdk::KEY_J, sdk::KEY_K, sdk::KEY_L, sdk::KEY_SEMICOLON,
		    sdk::KEY_APOSTROPHE,

		    // no key, then Z to /
		    sdk::KEY_NONE, sdk::KEY_Z, sdk::KEY_X, sdk::KEY_C, sdk::KEY_V,
		    sdk::KEY_B, sdk::KEY_N, sdk::KEY_M, sdk::KEY_COMMA, sdk::KEY_PERIOD,
		    sdk::KEY_SLASH,
		};
		// clang-format on
		static_assert( sizeof( us_codes ) == os::typing_place_count );

		// key_display_name would ask this keyboard, which isn't made yet.
		std::vector< keyboard_key_t > us_keyboard( ) {
			std::vector< keyboard_key_t > keys;

			for( const std::uint8_t code : us_codes ) {
				keyboard_key_t key{ };
				key.m_code    = code;
				key.m_ui_code = code;

				// the engine's name, which is a word for the semicolon, and a letter as a capital.
				if( code != sdk::KEY_NONE )
					copy_text( key.m_label, code == sdk::KEY_SEMICOLON ? ";" : engine_key_name( code ) );
				if( code <= sdk::KEY_Z )
					key.m_label[ 0 ] = uppercase( key.m_label[ 0 ] );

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

			return sdk::KEY_NONE;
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

			key.m_code    = us_code( keys[ index ].m_game_place );
			key.m_ui_code = us_code( keys[ index ].m_ui_place );
			copy_text( key.m_label, keys[ index ].m_label );
		}
	}

	const char* keyboard_label( std::int32_t code ) noexcept {
		if( !current( ).m_known || code == sdk::KEY_NONE )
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
		if( code == sdk::KEY_NONE )
			return code;

		for( const keyboard_key_t& key : keyboard( ) ) {
			if( key.m_ui_code == code && key.m_code != sdk::KEY_NONE )
				return key.m_code;
		}

		return code;
	}
}

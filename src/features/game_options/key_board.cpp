// the key map's picture: the keys' boxes, row by row, and the way from one to the next.
#include "key_board.h"

#include "settings/keyboard.h"
#include "settings/settings_keys.h"

#include <cmath>
#include <cstring>

namespace p2sr::game_options {
	namespace {
		constexpr float key_pitch{ 66.0f };
		constexpr float key_gap{ 5.0f };

		// a key with a name of its own. rows are counted from the letters', columns in keys.
		struct named_key_t {
			const char*  m_key;  // the engine's name
			const char*  m_label;
			board_part_t m_part;
			float        m_row;
			float        m_column;
			float        m_width;
			float        m_height;
		};

		constexpr float function_row{ 0.0f };
		constexpr float digit_row{ 1.2f };
		constexpr float top_row{ 2.2f };
		constexpr float home_row{ 3.2f };
		constexpr float bottom_row{ 4.2f };
		constexpr float space_row{ 5.2f };

		constexpr float cursor_column{ 15.25f };
		constexpr float pad_column{ 18.85f };

		constexpr board_part_t main_part{ board_part_t::keyboard };
		constexpr board_part_t pad_part{ board_part_t::number_pad };

		// clang-format off
		constexpr named_key_t named_keys[]{
		    { "ESCAPE", "Esc", main_part, function_row, 0.0f, 1.0f, 1.0f },
		    { "F1", "F1", main_part, function_row, 2.0f, 1.0f, 1.0f },
		    { "F2", "F2", main_part, function_row, 3.0f, 1.0f, 1.0f },
		    { "F3", "F3", main_part, function_row, 4.0f, 1.0f, 1.0f },
		    { "F4", "F4", main_part, function_row, 5.0f, 1.0f, 1.0f },
		    { "F5", "F5", main_part, function_row, 6.5f, 1.0f, 1.0f },
		    { "F6", "F6", main_part, function_row, 7.5f, 1.0f, 1.0f },
		    { "F7", "F7", main_part, function_row, 8.5f, 1.0f, 1.0f },
		    { "F8", "F8", main_part, function_row, 9.5f, 1.0f, 1.0f },
		    { "F9", "F9", main_part, function_row, 11.0f, 1.0f, 1.0f },
		    { "F10", "F10", main_part, function_row, 12.0f, 1.0f, 1.0f },
		    { "F11", "F11", main_part, function_row, 13.0f, 1.0f, 1.0f },
		    { "F12", "F12", main_part, function_row, 14.0f, 1.0f, 1.0f },
		    { "SCROLLLOCK", "Scroll", main_part, function_row, cursor_column + 1.0f, 1.0f, 1.0f },
		    { "PAUSE", "Pause", main_part, function_row, cursor_column + 2.0f, 1.0f, 1.0f },

		    { "BACKSPACE", "Backspace", main_part, digit_row, 13.0f, 2.0f, 1.0f },
		    { "TAB", "Tab", main_part, top_row, 0.0f, 1.5f, 1.0f },
		    { "CAPSLOCK", "Caps", main_part, home_row, 0.0f, 1.75f, 1.0f },
		    { "RSHIFT", "Right Shift", main_part, bottom_row, 12.25f, 2.75f, 1.0f },

		    { "CTRL", "Ctrl", main_part, space_row, 0.0f, 1.25f, 1.0f },
		    { "LWIN", "Win", main_part, space_row, 1.25f, 1.25f, 1.0f },
		    { "ALT", "Alt", main_part, space_row, 2.5f, 1.25f, 1.0f },
		    { "SPACE", "Space", main_part, space_row, 3.75f, 6.25f, 1.0f },
		    { "RALT", "Right Alt", main_part, space_row, 10.0f, 1.25f, 1.0f },
		    { "RWIN", "Right Win", main_part, space_row, 11.25f, 1.25f, 1.0f },
		    { "APP", "Menu", main_part, space_row, 12.5f, 1.25f, 1.0f },
		    { "RCTRL", "Right Ctrl", main_part, space_row, 13.75f, 1.25f, 1.0f },

		    { "INS", "Ins", main_part, digit_row, cursor_column, 1.0f, 1.0f },
		    { "HOME", "Home", main_part, digit_row, cursor_column + 1.0f, 1.0f, 1.0f },
		    { "PGUP", "PgUp", main_part, digit_row, cursor_column + 2.0f, 1.0f, 1.0f },
		    { "DEL", "Del", main_part, top_row, cursor_column, 1.0f, 1.0f },
		    { "END", "End", main_part, top_row, cursor_column + 1.0f, 1.0f, 1.0f },
		    { "PGDN", "PgDn", main_part, top_row, cursor_column + 2.0f, 1.0f, 1.0f },
		    { "UPARROW", "Up", main_part, bottom_row, cursor_column + 1.0f, 1.0f, 1.0f },
		    { "LEFTARROW", "Left", main_part, space_row, cursor_column, 1.0f, 1.0f },
		    { "DOWNARROW", "Down", main_part, space_row, cursor_column + 1.0f, 1.0f, 1.0f },
		    { "RIGHTARROW", "Right", main_part, space_row, cursor_column + 2.0f, 1.0f, 1.0f },

		    { "NUMLOCK", "Num", pad_part, digit_row, pad_column, 1.0f, 1.0f },
		    { "KP_SLASH", "/", pad_part, digit_row, pad_column + 1.0f, 1.0f, 1.0f },
		    { "KP_MULTIPLY", "*", pad_part, digit_row, pad_column + 2.0f, 1.0f, 1.0f },
		    { "KP_MINUS", "-", pad_part, digit_row, pad_column + 3.0f, 1.0f, 1.0f },
		    { "KP_HOME", "7", pad_part, top_row, pad_column, 1.0f, 1.0f },
		    { "KP_UPARROW", "8", pad_part, top_row, pad_column + 1.0f, 1.0f, 1.0f },
		    { "KP_PGUP", "9", pad_part, top_row, pad_column + 2.0f, 1.0f, 1.0f },
		    { "KP_PLUS", "+", pad_part, top_row, pad_column + 3.0f, 1.0f, 2.0f },
		    { "KP_LEFTARROW", "4", pad_part, home_row, pad_column, 1.0f, 1.0f },
		    { "KP_5", "5", pad_part, home_row, pad_column + 1.0f, 1.0f, 1.0f },
		    { "KP_RIGHTARROW", "6", pad_part, home_row, pad_column + 2.0f, 1.0f, 1.0f },
		    { "KP_END", "1", pad_part, bottom_row, pad_column, 1.0f, 1.0f },
		    { "KP_DOWNARROW", "2", pad_part, bottom_row, pad_column + 1.0f, 1.0f, 1.0f },
		    { "KP_PGDN", "3", pad_part, bottom_row, pad_column + 2.0f, 1.0f, 1.0f },
		    { "KP_ENTER", "Enter", pad_part, bottom_row, pad_column + 3.0f, 1.0f, 2.0f },
		    { "KP_INS", "0", pad_part, space_row, pad_column, 2.0f, 1.0f },
		    { "KP_DEL", ".", pad_part, space_row, pad_column + 2.0f, 1.0f, 1.0f },
		};

		// a mouse button's box, as it is drawn on the mouse.
		struct mouse_key_t {
			const char* m_key;
			const char* m_label;
			float       m_left;
			float       m_top;
			float       m_width;
			float       m_height;
		};

		constexpr mouse_key_t mouse_keys[]{
		    { "MOUSE1", "M1", 1256.0f, 8.0f, 84.0f, 156.0f },
		    { "MOUSE2", "M2", 1418.0f, 8.0f, 84.0f, 156.0f },
		    { "MWHEELUP", "\xE2\x86\x91", 1345.0f, 14.0f, 68.0f, 50.0f },
		    { "MOUSE3", "M3", 1345.0f, 69.0f, 68.0f, 46.0f },
		    { "MWHEELDOWN", "\xE2\x86\x93", 1345.0f, 120.0f, 68.0f, 50.0f },
		    { "MOUSE5", "M5", 1232.0f, 180.0f, 92.0f, 58.0f },
		    { "MOUSE4", "M4", 1232.0f, 244.0f, 92.0f, 58.0f },
		};
		// clang-format on

		board_key_t made_key( std::int32_t code, const char* label, float row, float column ) {
			// a little more air under the F-keys.
			const float below = row > 1.0f ? 4.0f : 0.0f;

			board_key_t key;
			key.m_code   = code;
			key.m_label  = label;
			key.m_left   = column * key_pitch;
			key.m_top    = row * key_pitch + below;
			key.m_width  = key_pitch - key_gap;
			key.m_height = key_pitch - key_gap;

			return key;
		}

		// a European keyboard has one key more beside the left Shift, and one before a tall Enter.
		constexpr std::size_t backslash_at{ 25 };
		constexpr std::size_t extra_at{ 37 };

		// the keys that type something, run by run: ` to =, Q to ], A to ', and Z to /.
		struct typing_run_t {
			std::size_t m_first;
			std::size_t m_count;
			float       m_row;
			float       m_column;
		};

		constexpr typing_run_t typing_runs[]{
		    { 0, 13, digit_row, 0.0f },
		    { 13, 12, top_row, 1.5f },
		    { 26, 11, home_row, 1.75f },
		    { 38, 10, bottom_row, 2.25f },
		};

		bool european( const std::vector< settings::keyboard_key_t >& typed ) noexcept {
			const bool us_sign = std::strcmp( typed[ backslash_at ].m_label, "\\" ) == 0;

			return !us_sign && typed[ extra_at ].m_label[ 0 ] != '\0';
		}

		board_key_t typing_key( std::size_t index, float row, float column ) {
			const settings::keyboard_key_t& typed = settings::keyboard( )[ index ];
			return made_key( typed.m_code, typed.m_label, row, column );
		}

		void add_typing_keys( std::vector< board_key_t >& keys ) {
			const bool extra = european( settings::keyboard( ) );

			for( const typing_run_t& run : typing_runs ) {
				for( std::size_t index = 0; index < run.m_count; ++index )
					keys.push_back(
					    typing_key( run.m_first + index, run.m_row, run.m_column + static_cast< float >( index ) ) );
			}

			// the backslash: a wide key over Enter, or one of the others beside a European Enter.
			board_key_t backslash = typing_key( backslash_at, extra ? home_row : top_row, extra ? 12.75f : 13.5f );
			if( !extra )
				backslash.m_width = 1.5f * key_pitch - key_gap;

			keys.push_back( backslash );

			if( extra )
				keys.push_back( typing_key( extra_at, bottom_row, 1.25f ) );

			// Enter and the left Shift, which are as wide as those leave them.
			board_key_t shift = made_key( settings::key_named( "SHIFT" ), "Shift", bottom_row, 0.0f );
			shift.m_width     = ( extra ? 1.25f : 2.25f ) * key_pitch - key_gap;
			keys.push_back( shift );

			board_key_t enter = made_key( settings::key_named( "ENTER" ), "Enter", extra ? top_row : home_row,
			                              extra ? 13.75f : 12.75f );
			enter.m_width     = ( extra ? 1.25f : 2.25f ) * key_pitch - key_gap;
			enter.m_height    = ( extra ? 2.0f : 1.0f ) * key_pitch - key_gap;
			keys.push_back( enter );
		}

		// how much two spans share.
		float shared( float start, float size, float other_start, float other_size ) noexcept {
			const float end       = start + size;
			const float other_end = other_start + other_size;

			return std::fmin( end, other_end ) - std::fmax( start, other_start );
		}
	}

	std::vector< board_key_t > board_keys( ) {
		std::vector< board_key_t > keys;
		add_typing_keys( keys );

		for( const named_key_t& named : named_keys ) {
			board_key_t key = made_key( settings::key_named( named.m_key ), named.m_label, named.m_row,
			                            named.m_column );

			key.m_part   = named.m_part;
			key.m_width  = named.m_width * key_pitch - key_gap;
			key.m_height = named.m_height * key_pitch - key_gap;
			keys.push_back( key );
		}

		for( const mouse_key_t& button : mouse_keys ) {
			board_key_t key;
			key.m_code   = settings::key_named( button.m_key );
			key.m_part   = board_part_t::mouse;
			key.m_label  = button.m_label;
			key.m_left   = button.m_left;
			key.m_top    = button.m_top;
			key.m_width  = button.m_width;
			key.m_height = button.m_height;
			keys.push_back( key );
		}

		return keys;
	}

	std::size_t next_key( const std::vector< board_key_t >& keys, std::size_t from, std::int32_t across,
	                      std::int32_t down, board_part_t hidden ) noexcept {
		if( from >= keys.size( ) )
			return 0;

		const board_key_t& start = keys[ from ];

		const float start_across = start.m_left + start.m_width / 2.0f;
		const float start_down   = start.m_top + start.m_height / 2.0f;

		std::size_t nearest{ from };
		float       best{ };

		for( std::size_t index = 0; index < keys.size( ); ++index ) {
			const board_key_t& key = keys[ index ];
			if( index == from || key.m_part == hidden || key.m_code == settings::key_none )
				continue;

			const float right = key.m_left + key.m_width / 2.0f - start_across;
			const float below = key.m_top + key.m_height / 2.0f - start_down;

			// is it that way at all?
			const float ahead = across != 0 ? right * static_cast< float >( across )
			                                : below * static_cast< float >( down );
			if( ahead <= 1.0f )
				continue;

			// off to the side counts more than far away, and a key in the same row or column comes first.
			const float aside = std::fabs( across != 0 ? below : right );
			const float lane  = across != 0 ? shared( start.m_top, start.m_height, key.m_top, key.m_height )
			                                : shared( start.m_left, start.m_width, key.m_left, key.m_width );
			const float cost  = ahead + aside * 2.0f + ( lane > 1.0f ? 0.0f : 10000.0f );

			if( nearest == from || cost < best ) {
				nearest = index;
				best    = cost;
			}
		}

		return nearest;
	}
}

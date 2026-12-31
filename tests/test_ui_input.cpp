#include "settings/settings_keys.h"
#include "elements/commit_field.h"
#include "elements/find_field.h"
#include "elements/number_steps.h"
#include "keyboard_layout_sdl.h"
#include "screen_input.h"
#include "settings/row_steps.h"

#include "test_support.h"
#include "tests.h"
#include "ui_backend.h"
#include "ui_test_support.h"
#include "window.h"

#include <RmlUi/Core/Input.h>

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

#include <RmlUi/Core.h>

namespace p2sr::tests {
	namespace {
		bool test_keys( ) {
			return rml_key( os::key_t::a ) == Rml::Input::KI_A && rml_key( os::key_t::z ) == Rml::Input::KI_Z &&
			       rml_key( os::key_t::digit_5 ) == Rml::Input::KI_5 &&
			       rml_key( os::key_t::f12 ) == Rml::Input::KI_F12 &&
			       rml_key( os::key_t::escape ) == Rml::Input::KI_ESCAPE &&
			       rml_key( os::key_t::page_up ) == Rml::Input::KI_PRIOR &&
			       rml_key( os::key_t::unknown ) == Rml::Input::KI_UNKNOWN;
		}

		// a key is what it types then.
		constexpr os::sdl_layout_t no_layout{ };

		// an SDL_Event's bytes: type at 0, window id at 8, then fields at
		// their SDL2 offsets.
		struct sdl_event_t {
			std::uint8_t m_bytes[ 56 ]{ };

			sdl_event_t( std::uint32_t type, std::uint32_t window ) {
				std::memcpy( m_bytes, &type, 4 );
				std::memcpy( m_bytes + 8, &window, 4 );
			}

			template < typename value_t >
			sdl_event_t& set( std::size_t offset, value_t value ) {
				std::memcpy( m_bytes + offset, &value, sizeof( value ) );
				return *this;
			}
		};

		bool test_sdl_keys( ) {
			return os::key_from_sdl( 'a' ) == os::key_t::a && os::key_from_sdl( '7' ) == os::key_t::digit_7 &&
			       os::key_from_sdl( 27 ) == os::key_t::escape && os::key_from_sdl( 0x4000003A ) == os::key_t::f1 &&
			       os::key_from_sdl( 0x40000045 ) == os::key_t::f12 &&
			       os::key_from_sdl( 0x40000052 ) == os::key_t::up &&
			       os::key_from_sdl( 0x400000E5 ) == os::key_t::right_shift &&
			       os::key_from_sdl( 0x40000046 ) == os::key_t::unknown &&
			       os::key_from_sdl( 'A' ) == os::key_t::unknown;
		}

		bool sdl_keys_decode( ) {
			os::input_event_t events[ 8 ]{ };

			// key down 'q' with left shift and right control, for window 3.
			sdl_event_t key( 0x300, 3 );
			key.set< std::int32_t >( 20, 'q' ).set< std::uint16_t >( 24, 0x0081 );

			if( os::decode_sdl_event( key.m_bytes, 3, no_layout, events, 8 ) != 1 ||
			    events[ 0 ].m_kind != os::input_kind_t::key_down || events[ 0 ].m_key != os::key_t::q ||
			    events[ 0 ].m_modifiers != ( os::modifier_shift | os::modifier_control ) )
				return false;

			// another window's event is ignored; window 0 takes any.
			if( os::decode_sdl_event( key.m_bytes, 4, no_layout, events, 8 ) != 0 ||
			    os::decode_sdl_event( key.m_bytes, 0, no_layout, events, 8 ) != 1 )
				return false;

			// a French keyboard's row of digits: "&" for 1, and "\xE0" for 0.
			key.set< std::int32_t >( 16, 30 ).set< std::int32_t >( 20, '&' );
			if( os::decode_sdl_event( key.m_bytes, 3, no_layout, events, 8 ) != 1 ||
			    events[ 0 ].m_key != os::key_t::digit_1 )
				return false;

			key.set< std::int32_t >( 16, 39 ).set< std::int32_t >( 20, 0xE0 );

			return os::decode_sdl_event( key.m_bytes, 3, no_layout, events, 8 ) == 1 &&
			       events[ 0 ].m_key == os::key_t::digit_0;
		}

		bool sdl_buttons_decode( ) {
			os::input_event_t events[ 8 ]{ };

			// right button at (12, 34) maps to button 1.
			sdl_event_t click( 0x401, 3 );
			click.set< std::uint8_t >( 16, 3 ).set< std::int32_t >( 20, 12 ).set< std::int32_t >( 24, 34 );

			if( os::decode_sdl_event( click.m_bytes, 3, no_layout, events, 8 ) != 1 ||
			    events[ 0 ].m_kind != os::input_kind_t::mouse_down || events[ 0 ].m_button != 1 ||
			    events[ 0 ].m_x != 12 || events[ 0 ].m_y != 34 )
				return false;

			// the side buttons (SDL's 4 and 5) are buttons 3 and 4; others are dropped.
			sdl_event_t side( 0x402, 3 );
			side.set< std::uint8_t >( 16, 5 );

			if( os::decode_sdl_event( side.m_bytes, 3, no_layout, events, 8 ) != 1 ||
			    events[ 0 ].m_kind != os::input_kind_t::mouse_up || events[ 0 ].m_button != 4 )
				return false;

			// and SDL's 4 is button 3.
			side.set< std::uint8_t >( 16, 4 );

			if( os::decode_sdl_event( side.m_bytes, 3, no_layout, events, 8 ) != 1 || events[ 0 ].m_button != 3 )
				return false;

			// the middle button.
			side.set< std::uint8_t >( 16, 2 );

			if( os::decode_sdl_event( side.m_bytes, 3, no_layout, events, 8 ) != 1 || events[ 0 ].m_button != 2 )
				return false;

			// a sixth button is dropped.
			side.set< std::uint8_t >( 16, 6 );

			if( os::decode_sdl_event( side.m_bytes, 3, no_layout, events, 8 ) != 0 )
				return false;

			return true;
		}

		bool test_sdl_events( ) {
			os::input_event_t events[ 8 ]{ };

			if( !sdl_keys_decode( ) || !sdl_buttons_decode( ) )
				return false;

			// a flipped wheel turns around.
			sdl_event_t wheel( 0x403, 3 );
			wheel.set< std::int32_t >( 20, 2 ).set< std::uint32_t >( 24, 1 );

			if( os::decode_sdl_event( wheel.m_bytes, 3, no_layout, events, 8 ) != 1 || events[ 0 ].m_wheel != -2.0f )
				return false;

			// 'a', U+00E9 and U+20AC in UTF-8 give three code points.
			sdl_event_t text( 0x303, 3 );
			const char  typed[]{ "a\xC3\xA9\xE2\x82\xAC" };
			std::memcpy( text.m_bytes + 12, typed, sizeof( typed ) );

			if( os::decode_sdl_event( text.m_bytes, 3, no_layout, events, 8 ) != 3 || events[ 0 ].m_character != 'a' ||
			    events[ 1 ].m_character != 0xE9 || events[ 2 ].m_character != 0x20AC )
				return false;

			// focus lost counts; other window events and unknown kinds don't.
			sdl_event_t focus( 0x200, 3 );
			focus.set< std::uint8_t >( 12, 13 );
			sdl_event_t moved( 0x200, 3 );
			moved.set< std::uint8_t >( 12, 4 );
			const sdl_event_t other( 0x700, 3 );

			return os::decode_sdl_event( focus.m_bytes, 3, no_layout, events, 8 ) == 1 &&
			       events[ 0 ].m_kind == os::input_kind_t::focus_lost &&
			       os::decode_sdl_event( moved.m_bytes, 3, no_layout, events, 8 ) == 0 &&
			       os::decode_sdl_event( other.m_bytes, 3, no_layout, events, 8 ) == 0 &&
			       os::decode_sdl_event( nullptr, 0, no_layout, events, 8 ) == 0;
		}

		// many steps add up without drifting.
		bool steps_run_ends_round( const step_policy_t& scaled ) {
			// a run of presses from 0 to 1000 and back ends on round values.
			double value = 0.0;

			for( int press = 0; press < 60; ++press )
				value = step_number( value, 1.0, scaled, 0.0, 1000.0, 0.01 );

			const bool up = value == 1000.0;

			// all the way down again.
			for( int press = 0; press < 80; ++press )
				value = step_number( value, -1.0, scaled, 0.0, 1000.0, 0.01 );

			// a float's 0.1 counts as 0.1.
			const bool floats =
			    std::fabs( step_number( static_cast< double >( 0.1f ), -1.0, scaled, 0.0, 1.0, 0.01 ) - 0.09 ) < 1e-9;

			return up && value == 0.0 && floats;
		}

		// number controls step alike: from typed values to the grid,
		// ten steps with Shift, a tenth with Alt but never finer than shown.
		bool test_number_steps( ) {
			const auto        close_to = []( double value, double wanted ) { return std::fabs( value - wanted ) < 1e-9; };
			const char* const plain[]{ "4", "-1", "0", "0" };
			const char* const shift[]{ "4", "1", "1", "0" };
			const char* const alt[]{ "4", "-1.000000", "0", "1" };
			const bool        asked = argument_steps( plain, 4, 1 ) == -1.0 && argument_steps( shift, 4, 1 ) == 10.0 &&
			                   close_to( argument_steps( alt, 4, 1 ), -0.1 ) && argument_steps( plain, 2, 1 ) == -1.0 &&
			                   argument_steps( plain, 1, 1 ) == 0.0;
			const bool plainly = close_to( stepped( 0.42, 1.0, 0.0, 0.05, 0.01 ), 0.45 ) &&
			                     close_to( stepped( 0.42, -1.0, 0.0, 0.05, 0.01 ), 0.4 ) &&
			                     close_to( stepped( 90.0, 1.0, 0.0, 5.0, 1.0 ), 95.0 );
			const bool large = close_to( stepped( 90.0, 10.0, 0.0, 1.0, 1.0 ), 100.0 ) &&
			                   close_to( stepped( 0.5, -10.0, 0.0, 0.05, 0.01 ), 0.0 );
			const bool fine = close_to( stepped( 0.4, 0.1, 0.0, 0.05, 0.01 ), 0.41 ) &&
			                  close_to( stepped( 90.0, -0.1, 0.0, 5.0, 1.0 ), 89.0 ) &&
			                  close_to( stepped( 3.0, 0.1, 0.0, 1.0, 1.0 ), 4.0 );

			// in the field: what it keeps, what the screen gets too.
			const field_action_t up   = field_key( ui_key::up, true, false );
			const field_action_t page = field_key( ui_key::page_down, true, false );
			const field_action_t left = field_key( ui_key::left, true, true );
			const bool           keys = up.m_key == field_key_t::stepped && up.m_direction == 1 && !up.m_large &&
			                  page.m_direction == -1 && page.m_large &&
			                  field_key( ui_key::up, false, true ).m_key == field_key_t::typing &&
			                  field_key( ui_key::escape, true, false ).m_key == field_key_t::cancel &&
			                  field_key( ui_key::del, true, true ).m_key == field_key_t::typing &&
			                  left.m_key == field_key_t::stepped && left.m_direction == -1 && !left.m_large &&
			                  field_key( ui_key::right, true, false ).m_key == field_key_t::typing &&
			                  field_key( ui_key::right, false, true ).m_key == field_key_t::typing &&
			                  field_key( ui_key::f1, true, false ).m_key == field_key_t::passed;

			return asked && plainly && large && fine && keys;
		}

		// a step that suits the value. Each case: from, presses, to.
		bool test_scaled_steps( ) {
			struct case_t {
				double        m_from;
				double        m_steps;
				double        m_to;
				step_policy_t m_policy;
				double        m_minimum;
				double        m_maximum;
				double        m_finest;
			};

			const step_policy_t scaled = scaled_steps( 0.01 );
			const step_policy_t fine   = scaled_steps( 0.01, 0.1 );
			const step_policy_t volume = settings::row_steps( "volume" );
			const case_t        cases[]{
                // the decade edges, both ways.
                { 1.0, -1.0, 0.9, scaled, 0.0, 1000.0, 0.01 },
                { 0.9, 1.0, 1.0, scaled, 0.0, 1000.0, 0.01 },
                { 1.0, 1.0, 2.0, scaled, 0.0, 1000.0, 0.01 },
                { 10.0, -1.0, 9.0, scaled, 0.0, 1000.0, 0.01 },
                { 9.0, 1.0, 10.0, scaled, 0.0, 1000.0, 0.01 },
                { 10.0, 1.0, 20.0, scaled, 0.0, 1000.0, 0.01 },
                { 100.0, -1.0, 90.0, scaled, 0.0, 1000.0, 0.01 },
                { 0.1, -1.0, 0.09, scaled, 0.0, 1000.0, 0.01 },
                { 0.01, -1.0, 0.0, scaled, 0.0, 1000.0, 0.01 },
                { 0.0, 1.0, 0.01, scaled, 0.0, 1000.0, 0.01 },
                // typed values go to the grid of their decade.
                { 0.42, 1.0, 0.5, scaled, 0.0, 1000.0, 0.01 },
                { 15.0, -1.0, 10.0, scaled, 0.0, 1000.0, 0.01 },
                { 95.0, 1.0, 100.0, scaled, 0.0, 1000.0, 0.01 },
                // negative values mirror: toward zero takes the smaller decade.
                { -1.0, 1.0, -0.9, scaled, -10.0, 10.0, 0.01 },
                { -0.9, -1.0, -1.0, scaled, -10.0, 10.0, 0.01 },
                { -5.0, -1.0, -6.0, scaled, -10.0, 10.0, 0.01 },
                // whole numbers never step below 1
                { 0.0, 1.0, 1.0, scaled_steps( ), 0.0, 1000.0, 1.0 },
                { 1.0, -1.0, 0.0, scaled_steps( ), 0.0, 1000.0, 1.0 },
                { 3.0, 0.1, 4.0, scaled_steps( ), 0.0, 1000.0, 1.0 },
                // Shift is ten of the scaled step, Alt a tenth.
                { 5.0, 10.0, 15.0, scaled, 0.0, 1000.0, 0.01 },
                { 50.0, -10.0, 0.0, scaled, 0.0, 1000.0, 0.01 },
                { 5.0, 0.1, 5.1, scaled, 0.0, 1000.0, 0.01 },
                { 0.5, -0.1, 0.49, scaled, 0.0, 1000.0, 0.01 },
                // the range's ends hold.
                { 900.0, 1.0, 1000.0, scaled, 0.0, 1000.0, 0.01 },
                { 1000.0, 1.0, 1000.0, scaled, 0.0, 1000.0, 0.01 },
                { 0.5, -10.0, 0.25, scaled, 0.25, 1.0, 0.01 },
                // a share: sensitivity's 0.01s below 1 and 0.1s up to 10
                { 0.5, 1.0, 0.51, fine, 0.01, 20.0, 0.01 },
                { 1.0, -1.0, 0.99, fine, 0.01, 20.0, 0.01 },
                { 2.5, 1.0, 2.6, fine, 0.01, 20.0, 0.01 },
                // a volume: 1s up to 10, 5s above.
                { 0.0, 1.0, 1.0, volume, 0.0, 100.0, 1.0 },
                { 10.0, -1.0, 9.0, volume, 0.0, 100.0, 1.0 },
                { 10.0, 1.0, 15.0, volume, 0.0, 100.0, 1.0 },
                { 100.0, -1.0, 95.0, volume, 0.0, 100.0, 1.0 },
                // automatic: scaled, never more than crosses the range in 30
                { 4.0, 1.0, 5.0, step_policy_t{ }, 0.0, 1000.0, 1.0 },
                { 100.0, 1.0, 150.0, step_policy_t{ }, 0.0, 1000.0, 1.0 },
                { 1.0, 1.0, 1.05, step_policy_t{ }, 0.5, 2.0, 0.01 },
                { 3.0, 1.0, 4.0, step_policy_t{ }, 0.0, 16.0, 1.0 },
                { 12.0, 1.0, 13.0, step_policy_t{ }, 0.0, 16.0, 1.0 },
                // fixed and listed.
                { 90.0, 1.0, 91.0, fixed_steps( 1.0 ), 45.0, 140.0, 1.0 },
                { 47.0, -1.0, 45.0, fixed_steps( 5.0 ), 45.0, 140.0, 1.0 },
                { 75.0, 1.0, 120.0, listed_steps( frame_rates ), 30.0, 999.0, 1.0 },
                { 75.0, -1.0, 60.0, listed_steps( frame_rates ), 30.0, 999.0, 1.0 },
                { 500.0, 1.0, 999.0, listed_steps( frame_rates ), 30.0, 999.0, 1.0 },
                { 999.0, 1.0, 999.0, listed_steps( frame_rates ), 30.0, 999.0, 1.0 },
                { 30.0, -10.0, 30.0, listed_steps( frame_rates ), 30.0, 999.0, 1.0 },
            };
			bool passed = true;

			for( const case_t& each : cases ) {
				const double to = step_number( each.m_from, each.m_steps, each.m_policy, each.m_minimum, each.m_maximum,
				                               each.m_finest );

				// on the grid: off by no more than a double's rounding.
				if( to != each.m_to && std::fabs( to - each.m_to ) > 1e-12 * std::max( 1.0, std::fabs( each.m_to ) ) ) {
					std::printf( "\n  %g by %g: %.17g, not %g", each.m_from, each.m_steps, to, each.m_to );
					passed = false;
				}
			}

			const bool presses = steps_run_ends_round( scaled );

			return passed && presses;
		}

		// what a pressed key does to a find field that is empty or filled.
		find_field::action_t find_press( os::key_t key, std::uint32_t modifiers, bool filled ) {
			os::input_event_t event{ };
			event.m_kind      = os::input_kind_t::key_down;
			event.m_key       = key;
			event.m_modifiers = modifiers;

			return find_field::action_for( event, filled );
		}

		// Ctrl+F finds a screen's search, Escape empties it before it leaves
		// the screen, and every other key goes where it went.
		bool test_find_field( ) {
			using find_field::action_t;
			os::input_event_t released{ };
			released.m_kind      = os::input_kind_t::key_up;
			released.m_key       = os::key_t::f;
			released.m_modifiers = os::modifier_control;

			return find_press( os::key_t::f, os::modifier_control, false ) == action_t::focus &&
			       find_press( os::key_t::f, os::modifier_control, true ) == action_t::focus &&
			       find_press( os::key_t::f, 0, true ) == action_t::none &&
			       find_press( os::key_t::escape, 0, true ) == action_t::clear &&
			       find_press( os::key_t::escape, 0, false ) == action_t::none &&
			       find_field::action_for( released, true ) == action_t::none;
		}

		// the settings screen's key map: RmlUi key identifiers and mouse
		// buttons to the engine's codes, and names both ways.
		bool test_settings_keys( ) {
			return settings::key_from_ui( 12 ) == sdk::KEY_A && settings::key_from_ui( 37 ) == sdk::KEY_Z &&
			       settings::key_from_ui( 2 ) == sdk::KEY_0 && settings::key_from_ui( 1 ) == sdk::KEY_SPACE &&
			       settings::key_from_ui( 81 ) == sdk::KEY_ESCAPE && settings::key_from_ui( 107 ) == sdk::KEY_F1 &&
			       settings::key_from_ui( 118 ) == sdk::KEY_F12 && settings::key_from_ui( 51 ) == sdk::KEY_PAD_0 &&
			       settings::key_from_ui( 91 ) == sdk::KEY_UP && settings::key_from_ui( 138 ) == sdk::KEY_LSHIFT &&
			       settings::key_from_ui( 0 ) == sdk::KEY_NONE &&
			       settings::key_from_ui( 200 ) == sdk::KEY_NONE &&
			       settings::key_from_mouse_button( 0 ) == sdk::MOUSE_LEFT &&
			       settings::key_from_mouse_button( 4 ) == sdk::MOUSE_5 &&
			       settings::key_from_mouse_button( 5 ) == sdk::KEY_NONE &&
			       std::strcmp( settings::engine_key_name( sdk::KEY_A ), "a" ) == 0 &&
			       std::strcmp( settings::engine_key_name( sdk::KEY_SPACE ), "SPACE" ) == 0 &&
			       std::strcmp( settings::engine_key_name( sdk::MOUSE_LEFT ), "MOUSE1" ) == 0 &&
			       settings::engine_key_name( sdk::KEY_NONE ) == nullptr &&
			       settings::engine_key_name( settings::key_last + 1 ) == nullptr &&
			       std::strcmp( settings::key_display_name( sdk::KEY_A ), "A" ) == 0 &&
			       std::strcmp( settings::key_display_name( sdk::KEY_NONE ), "Not bound" ) == 0 &&
			       std::strcmp( settings::key_display_name( sdk::KEY_PAGEUP ), "Page Up" ) == 0 &&
			       std::strcmp( settings::key_display_name( sdk::KEY_LBRACKET ), "[" ) == 0 && settings::key_named( "SPACE" ) == sdk::KEY_SPACE &&
			       settings::key_named( "mwheeldown" ) == sdk::MOUSE_WHEEL_DOWN &&
			       settings::key_named( "a" ) == sdk::KEY_A && settings::key_named( "" ) == sdk::KEY_NONE &&
			       settings::key_named( "nope" ) == sdk::KEY_NONE &&
			       settings::key_named( nullptr ) == sdk::KEY_NONE;
		}

		std::int32_t captured_code( const char* key, const char* button, const char* wheel ) {
			const char* arguments[]{ key, button, wheel };
			return settings::key_from_capture( arguments, 3 );
		}

		// a key capture's event arguments (key identifier, button, wheel), as
		// RML hands them over, to engine codes.
		bool test_capture_keys( ) {
			ui_capture_t      capture{ };
			os::input_event_t text{ };
			text.m_kind = os::input_kind_t::text;
			os::input_event_t unknown{ };
			unknown.m_kind = os::input_kind_t::key_down;
			unknown.m_key  = os::key_t::unknown;
			os::input_event_t still{ };
			still.m_kind = os::input_kind_t::mouse_wheel;

			return captured_code( "1", "-1", "0" ) == 65 &&
			       captured_code( "1.000000", "-1.000000", "0.000000" ) == 65 &&
			       captured_code( "0", "0", "0" ) == sdk::MOUSE_LEFT &&
			       captured_code( "0", "4", "0" ) == sdk::MOUSE_5 &&
			       captured_code( "0", "-1", "-1" ) == sdk::MOUSE_WHEEL_UP &&
			       captured_code( "0", "-1", "1" ) == sdk::MOUSE_WHEEL_DOWN &&
			       captured_code( "0", "-1", "0" ) == sdk::KEY_NONE &&
			       captured_code( "0", "7", "0" ) == sdk::KEY_NONE && !capture_input( text, capture ) &&
			       !capture_input( unknown, capture ) && !capture_input( still, capture );
		}

		// an event of a mouse button, as an open capture takes it.
		ui_capture_t pressed_button( std::int32_t button ) {
			os::input_event_t event{ };
			event.m_kind   = os::input_kind_t::mouse_down;
			event.m_button = button;

			ui_capture_t capture{ };
			capture_input( event, capture );
			return capture;
		}

		// a page's open popup, as the client's own page writes it: does this button also press what is under the mouse,
		// or not, as expected?
		bool popup_is( Rml::Context& context, const char* page, std::int32_t button, bool expected ) {
			const std::string text  = read_text( fixture_path( page ) );
			const std::size_t start = text.find( "<div id=\"key-capture\"" );
			if( start == std::string::npos )
				return false;

			// its tag alone: no page's data model is here.
			std::string popup = text.substr( start, text.find( '>', start ) - start ) + "></div>";
			for( std::size_t at = popup.find( "data-" ); at != std::string::npos; at = popup.find( "data-", at ) )
				popup.erase( at, popup.find( "\"", popup.find( "\"", at ) + 1 ) + 1 - at );

			Rml::ElementDocument* document =
			    context.LoadDocumentFromMemory( "<rml><head></head><body>" + popup + "</body></rml>" );
			const Rml::Element* element = document ? document->GetElementById( ui_capture::element_id ) : nullptr;
			const bool          same    = element && passes_capture( pressed_button( button ), *element ) == expected;
			context.UnloadDocument( document );

			return same;
		}

		// a settings row's menu lets a right press through to the row under the mouse, and no other button. every other
		// popup swallows them all.
		bool test_press_under_popup( ) {
			Rml::SystemInterface system;
			list_render_t        render;
			Rml::SetSystemInterface( &system );
			Rml::SetRenderInterface( &render );
			if( !Rml::Initialise( ) )
				return false;

			const char* const others[]{ "../src/ui/theme/dropdown.rml", "../src/ui/theme/colour_picker.rml",
			                            "../src/ui/screens/game_options/custom_actions.rml",
			                            "../src/ui/screens/game_options/game_options.rml",
			                            "../src/ui/screens/settings/settings_bars.rml" };
			const char* const row_menu{ "../src/ui/screens/settings/settings_row.rml" };

			checks_t check;
			if( Rml::Context* context = Rml::CreateContext( "popups", { 640, 360 } ) ) {
				check( popup_is( *context, row_menu, ui_mouse::right, true ) );
				check( popup_is( *context, row_menu, ui_mouse::left, false ) );
				for( const char* page : others )
					check( popup_is( *context, page, ui_mouse::right, false ) );
			}
			else
				check( false );

			Rml::RemoveContext( "popups" );
			Rml::Shutdown( );

			return check.m_passed;
		}

		// with no screen open, the moves a captured cursor's re-centring
		// sends every frame are parked, never queued; the screen that opens
		// gets the last one, once. Keys and clicks stay the game's.
		bool test_parked_pointer( ) {
			using kind_t = os::input_kind_t;
			ParkedPointer pointer;
			std::int32_t  x{ };

			std::int32_t y{ };
			if( pointer.take( x, y ) )
				return false;

			for( std::int32_t frame = 0; frame < 1000; ++frame ) {
				if( route_input( kind_t::mouse_move, false ) != input_route_t::park )
					return false;

				pointer.park( frame % 2 ? 640 : 652 + frame, frame % 2 ? 360 : 355 );
			}

			const bool last = pointer.take( x, y ) && x == 640 && y == 360 && !pointer.take( x, y );

			pointer.park( -20, 70000 );
			const bool clamped = pointer.take( x, y ) && x == -20 && y == 32767;
			pointer.park( 5, 5 );
			pointer.clear( );

			return last && clamped && !pointer.take( x, y ) &&
			       route_input( kind_t::mouse_down, false ) == input_route_t::game &&
			       route_input( kind_t::key_down, false ) == input_route_t::game &&
			       route_input( kind_t::focus_lost, false ) == input_route_t::queue &&
			       route_input( kind_t::mouse_move, true ) == input_route_t::queue &&
			       route_input( kind_t::mouse_down, true ) == input_route_t::queue;
		}

		os::input_event_t input_event( os::input_kind_t kind, os::key_t key = os::key_t::unknown ) {
			os::input_event_t made{ };
			made.m_kind = kind;
			made.m_key  = key;

			return made;
		}

		// of moves in a row only the last counts; clicks, the wheel and keys between them keep their order and place.
		bool test_moves_in_a_row( ) {
			using kind_t = os::input_kind_t;

			constexpr kind_t sent[]{ kind_t::mouse_move, kind_t::mouse_move, kind_t::mouse_down, kind_t::mouse_move,
			                         kind_t::mouse_move, kind_t::mouse_move, kind_t::mouse_up, kind_t::mouse_wheel,
			                         kind_t::mouse_move, kind_t::key_down, kind_t::mouse_move, kind_t::mouse_move };

			// which of them count.
			std::vector< std::size_t > counted;

			for( std::size_t index = 0; index < std::size( sent ); ++index ) {
				const bool last = index + 1 == std::size( sent );
				if( last || !overtaken( input_event( sent[ index ] ), input_event( sent[ index + 1 ] ) ) )
					counted.push_back( index );
			}

			return counted == std::vector< std::size_t >{ 1, 2, 5, 6, 7, 8, 9, 11 };
		}

		// a key held when a screen opens acts on it only once let go
		// and pressed again; its repeats and their text are dropped. A key
		// pressed while the screen shows keeps repeating into it.
		bool test_stale_keys_screens( ) {
			StaleKeys keys;

			// W walks in the map, then the CM finish screen opens.
			const bool walked = !keys.drop( input_event( os::input_kind_t::key_down, os::key_t::w ) ) &&
			                    !keys.drop( input_event( os::input_kind_t::key_down, os::key_t::w ) );
			keys.screen_opened( );
			const bool held_into = keys.drop( input_event( os::input_kind_t::key_down, os::key_t::w ) ) &&
			                       keys.drop( input_event( os::input_kind_t::text ) ) &&
			                       keys.drop( input_event( os::input_kind_t::key_down, os::key_t::w ) );

			// Down pressed on the screen repeats into it; W stays stale.
			const bool fresh = !keys.drop( input_event( os::input_kind_t::key_down, os::key_t::down ) ) &&
			                   !keys.drop( input_event( os::input_kind_t::key_down, os::key_t::down ) ) &&
			                   keys.drop( input_event( os::input_kind_t::key_down, os::key_t::w ) );

			// let go and pressed again: W watches the demo, and types.
			const bool again = !keys.drop( input_event( os::input_kind_t::key_up, os::key_t::w ) ) &&
			                   !keys.drop( input_event( os::input_kind_t::key_down, os::key_t::w ) ) &&
			                   !keys.drop( input_event( os::input_kind_t::text ) ) &&
			                   !keys.drop( input_event( os::input_kind_t::key_down, os::key_t::w ) );

			// Enter pressed on one screen opens the next: stale there.
			// (Down, still held from the screen before, too.)
			const bool enter_down = !keys.drop( input_event( os::input_kind_t::key_down, os::key_t::enter ) );
			keys.screen_opened( );
			const bool next = enter_down && keys.drop( input_event( os::input_kind_t::key_down, os::key_t::enter ) ) &&
			                  keys.drop( input_event( os::input_kind_t::key_down, os::key_t::down ) );

			// a lost focus lets every key go: the next press is new.
			keys.screen_opened( );
			const bool focus = keys.drop( input_event( os::input_kind_t::key_down, os::key_t::down ) ) &&
			                   !keys.drop( input_event( os::input_kind_t::focus_lost ) ) &&
			                   !keys.drop( input_event( os::input_kind_t::key_down, os::key_t::down ) ) &&
			                   !keys.drop( input_event( os::input_kind_t::key_down, os::key_t::enter ) );

			// keys with no name are never stale.
			keys.screen_opened( );
			const bool unnamed = !keys.drop( input_event( os::input_kind_t::key_down ) ) &&
			                     !keys.drop( input_event( os::input_kind_t::text ) );

			return walked && held_into && fresh && again && next && focus && unnamed;
		}

		// the game's own key state stays: a key held through the menu, a restart and a load is only the UI's to
		// ignore. With no screen open its repeats and release still reach the game, so a held +forward drives on.
		bool test_stale_keys_game( ) {
			using kind_t = os::input_kind_t;
			StaleKeys         keys;
			os::input_event_t w{ };
			w.m_kind = kind_t::key_down;
			w.m_key  = os::key_t::w;

			// pressed in the map: the game's, as before.
			const bool pressed = !keys.drop( w ) && route_input( kind_t::key_down, false ) == input_route_t::game;

			// the escape menu, then the loading screen: stale to both.
			keys.screen_opened( );
			keys.screen_opened( );
			const bool in_menus = keys.drop( w );

			// the load is over and no screen is open: the repeats go to the
			// game again (push_input drops a stale key only while one is).
			const bool after = route_input( kind_t::key_down, false ) == input_route_t::game;

			// the release reaches the game from any screen.
			w.m_kind            = kind_t::key_up;
			const bool released = !keys.drop( w ) && os::always_reaches_game( kind_t::key_up ) &&
			                      !os::always_reaches_game( kind_t::key_down );

			return pressed && in_menus && after && released;
		}

		// a press as push_input queues it.
		queued_input_t queued_press( StaleKeys& keys, os::key_t key ) {
			const os::input_event_t press = input_event( os::input_kind_t::key_down, key );
			const queued_input_t    queued{ press, keys.repeats( press ) };
			keys.drop( press );

			return queued;
		}

		// a key repeats from its second press on, until it is let go or the window loses the focus.
		bool test_key_repeats( ) {
			constexpr os::key_t del = os::key_t::delete_key;
			StaleKeys           keys;

			// a held Del, with another key pressed meanwhile.
			const bool first = !queued_press( keys, del ).m_repeat;
			const bool held  = queued_press( keys, del ).m_repeat && !queued_press( keys, os::key_t::down ).m_repeat &&
			                  queued_press( keys, del ).m_repeat;

			// its release is no press, and the next press is a new one.
			const os::input_event_t release = input_event( os::input_kind_t::key_up, del );
			const bool              let_go  = !keys.repeats( release );
			keys.drop( release );
			const bool again = !queued_press( keys, del ).m_repeat;

			// let go in another window.
			keys.drop( input_event( os::input_kind_t::focus_lost ) );
			const bool returned = !queued_press( keys, del ).m_repeat;

			// keys without a name can't be told apart.
			const bool unnamed = !queued_press( keys, os::key_t::unknown ).m_repeat &&
			                     !queued_press( keys, os::key_t::unknown ).m_repeat;

			return first && held && let_go && again && returned && unnamed;
		}

		// on a screen without a text, held keys that do something act once. all others repeat.
		bool test_held_keys_act_once( ) {
			using os::key_t;

			for( std::size_t index = 0; index < static_cast< std::size_t >( key_t::count ); ++index ) {
				const auto              key   = static_cast< key_t >( index );
				const os::input_event_t press = input_event( os::input_kind_t::key_down, key );

				const bool letter = key >= key_t::a && key <= key_t::z;
				const bool once   = letter || key == key_t::enter || key == key_t::numpad_enter || key == key_t::space ||
				                  key == key_t::delete_key || key == key_t::escape || key == key_t::tab;

				if( !reaches_screens( { press, false }, nullptr ) || reaches_screens( { press, true }, nullptr ) == once ) {
					std::printf( "  key %d\n", static_cast< int >( index ) );
					return false;
				}
			}

			return true;
		}

		// a small page with this body tag and the focus on this element: whether the repeats of these keys reach it.
		struct page_repeats_t {
			bool m_space{ };
			bool m_del{ };
			bool m_enter{ };
			bool m_escape{ };
			bool m_tab{ };
			bool m_f{ };
			bool m_h{ };
			bool m_undo{ };  // Ctrl+Z
		};

		bool repeats( const Rml::Element* focus, os::key_t key, std::uint32_t modifiers = 0 ) {
			os::input_event_t press = input_event( os::input_kind_t::key_down, key );
			press.m_modifiers       = modifiers;

			return reaches_screens( { press, true }, focus );
		}

		page_repeats_t page_repeats( Rml::Context& context, const std::string& body, const std::string& element ) {
			const std::string     page     = "<rml><head></head>" + body + element + "</body></rml>";
			Rml::ElementDocument* document = context.LoadDocumentFromMemory( page );
			if( !document )
				return { };

			document->Show( );
			document->GetElementById( "focus" )->Focus( );

			const Rml::Element* const focus = context.GetFocusElement( );
			page_repeats_t            result{ };
			result.m_space  = repeats( focus, os::key_t::space );
			result.m_del    = repeats( focus, os::key_t::delete_key );
			result.m_enter  = repeats( focus, os::key_t::enter );
			result.m_escape = repeats( focus, os::key_t::escape );
			result.m_tab    = repeats( focus, os::key_t::tab );
			result.m_f      = repeats( focus, os::key_t::f );
			result.m_h      = repeats( focus, os::key_t::h );
			result.m_undo   = repeats( focus, os::key_t::z, os::modifier_control );

			context.UnloadDocument( document );
			context.Update( );

			return result;
		}

		// the <body ...> of a screen's page.
		std::string body_tag( const char* screen ) {
			const std::string name = screen;
			const std::string page = read_text( fixture_path( ( "../src/ui/screens/" + name + "/" + name + ".rml" ).c_str( ) ) );
			const std::size_t from = page.find( "<body" );

			return from == std::string::npos ? std::string{ } : page.substr( from, page.find( '>', from ) + 1 - from );
		}

		// what has the focus on such a page.
		constexpr const char* focused_row{ "<div id=\"focus\" style=\"tab-index: auto; focus: auto;\">row</div>" };
		constexpr const char* focused_field{ "<input id=\"focus\" type=\"text\"/>" };

		// runs a check on small pages in RmlUi.
		bool with_pages( bool ( *check )( Rml::Context& context ) ) {
			Rml::SystemInterface system;
			list_render_t        render;
			Rml::SetSystemInterface( &system );
			Rml::SetRenderInterface( &render );

			if( !Rml::Initialise( ) )
				return false;

			Rml::Context* const context = Rml::CreateContext( "held_keys", { 640, 360 } );
			const bool          holds   = context && check( *context );
			Rml::RemoveContext( "held_keys" );
			Rml::Shutdown( );

			return holds;
		}

		// where a text is edited, held keys go on typing and deleting; Enter, Esc and Ctrl+Z act once there too.
		bool edits( const page_repeats_t& page ) {
			const bool typed = page.m_space && page.m_del && page.m_tab && page.m_f && page.m_h;
			return typed && !page.m_enter && !page.m_escape && !page.m_undo;
		}

		bool text_pages( Rml::Context& context ) {
			const page_repeats_t on_row = page_repeats( context, body_tag( "demos" ), focused_row );
			const bool           once   = !on_row.m_space && !on_row.m_del && !on_row.m_tab && !on_row.m_f && !on_row.m_h && !on_row.m_undo;

			return once && edits( page_repeats( context, body_tag( "demos" ), focused_field ) ) &&
			       edits( page_repeats( context, body_tag( "console" ), focused_row ) ) &&
			       edits( page_repeats( context, body_tag( "chat" ), focused_row ) );
		}

		bool test_held_keys_in_text( ) {
			return with_pages( &text_pages );
		}

		// the pages that name a key worth holding: only that one goes on there.
		bool naming_pages( Rml::Context& context ) {
			// F steps the playback frame by frame; H and the others switch something.
			const page_repeats_t playback = page_repeats( context, body_tag( "playback" ), focused_row );
			bool                 all      = playback.m_f && !playback.m_h && !playback.m_tab && !playback.m_enter;

			// Tab moves the place here.
			for( const char* screen : { "challenge_mode", "hud_editor", "game_options" } ) {
				const page_repeats_t page = page_repeats( context, body_tag( screen ), focused_row );
				const bool           good = page.m_tab && !page.m_f && !page.m_undo;
				all                       = all && good;

				if( !good )
					std::printf( "  %s: tab=%d f=%d undo=%d\n", screen, page.m_tab, page.m_f, page.m_undo );
			}

			// and it switches something here.
			for( const char* screen : { "main_menu", "coop_lobby", "practice", "fullgame_menu", "cm_finish" } ) {
				const page_repeats_t page = page_repeats( context, body_tag( screen ), focused_row );
				all                       = all && !page.m_tab && !page.m_f;

				if( page.m_tab || page.m_f )
					std::printf( "  %s: tab=%d f=%d\n", screen, page.m_tab, page.m_f );
			}

			return all;
		}

		bool test_held_keys_named( ) {
			return with_pages( &naming_pages );
		}

		// a screen that counts the presses of Z it gets, with Ctrl or without.
		class UndoScreen final : public Rml::EventListener {
		public:
			void ProcessEvent( Rml::Event& event ) override {
				if( event.GetParameter< int >( "key_identifier", 0 ) == Rml::Input::KI_Z )
					++( event.GetParameter< bool >( "ctrl_key", false ) ? m_undos : m_letters );
			}

			int m_undos{ };
			int m_letters{ };
		};

		// whether Ctrl+Z reaches the screen, once, as the field gets the focus and after Enter, and not while something
		// typed isn't set yet.
		bool undo_from_field( Rml::Context& context ) {
			Rml::ElementDocument* document = context.LoadDocumentFromMemory(
			    "<rml><head></head><body><input id=\"field\" type=\"text\" data-event-commit=\"set()\"/></body></rml>" );
			if( !document )
				return false;

			UndoScreen screen;
			watch_commit_fields( document );
			document->AddEventListener( Rml::EventId::Keydown, &screen );
			document->Show( );
			document->GetElementById( "field" )->Focus( );

			context.ProcessKeyDown( Rml::Input::KI_Z, Rml::Input::KM_CTRL );
			const int fresh = screen.m_undos;

			context.ProcessTextInput( '5' );
			context.ProcessKeyDown( Rml::Input::KI_Z, Rml::Input::KM_CTRL );
			const int typed = screen.m_undos;

			context.ProcessKeyDown( Rml::Input::KI_RETURN, 0 );
			context.ProcessKeyDown( Rml::Input::KI_Z, Rml::Input::KM_CTRL );
			context.ProcessKeyDown( Rml::Input::KI_Z, 0 );
			const bool entered = context.GetFocusElement( ) == document->GetElementById( "field" );

			document->RemoveEventListener( Rml::EventId::Keydown, &screen );
			context.UnloadDocument( document );
			context.Update( );

			if( !( fresh == 1 && typed == 1 && screen.m_undos == 2 && screen.m_letters == 0 && entered ) )
				std::printf( "  fresh=%d typed=%d entered=%d letters=%d focus=%d\n", fresh, typed, screen.m_undos,
				             screen.m_letters, entered );

			return fresh == 1 && typed == 1 && screen.m_undos == 2 && screen.m_letters == 0 && entered;
		}

		// Ctrl+Z in a field is the screen's Undo, but not while something typed there isn't set yet. a plain Z is the
		// field's.
		bool test_field_undo( ) {
			const bool rule = screen_undo( ui_key::z, true, false ) && !screen_undo( ui_key::z, true, true ) &&
			                  !screen_undo( ui_key::z, false, false ) && !screen_undo( ui_key::v, true, false );

			Rml::SystemInterface system;
			list_render_t        render;
			Rml::SetSystemInterface( &system );
			Rml::SetRenderInterface( &render );

			if( !Rml::Initialise( ) )
				return false;

			Rml::Context* context = Rml::CreateContext( "field_undo", { 640, 360 } );
			const bool    field   = context && undo_from_field( *context );
			Rml::RemoveContext( "field_undo" );
			Rml::Shutdown( );

			return rule && field;
		}

		constexpr test_t tests[]{
		    { "ui keys", test_keys },
		    { "ui sdl keys", test_sdl_keys },
		    { "ui sdl events", test_sdl_events },
		    { "ui find field keys", test_find_field },
		    { "ui field undo", test_field_undo },
		    { "ui number steps", test_number_steps },
		    { "ui scaled steps", test_scaled_steps },
		    { "settings keys", test_settings_keys },
		    { "settings capture keys", test_capture_keys },
		    { "press under an open popup", test_press_under_popup },
		    { "parked pointer", test_parked_pointer },
		    { "moves in a row", test_moves_in_a_row },
		    { "held keys don't act on the next screen", test_stale_keys_screens },
		    { "held keys stay the game's", test_stale_keys_game },
		    { "held keys repeat until they are let go", test_key_repeats },
		    { "held keys act once on a screen", test_held_keys_act_once },
		    { "held keys repeat in a text", test_held_keys_in_text },
		    { "held keys repeat where a screen names them", test_held_keys_named },
		};
	}

	const add_tests_t add{ tests };
}

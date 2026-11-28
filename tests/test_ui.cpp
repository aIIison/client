#include "ui_image.h"
#include "render_d3d9.h"
#include "render_hook.h"
#include "tests.h"
#include "ui.h"
#include "ui_backend.h"
#include "window.h"

#include <RmlUi/Core/Input.h>

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

namespace p2sr::tests {
	namespace {
		// an 18-byte TGA header for width x height at bits per pixel.
		std::vector< std::uint8_t > tga_header( std::uint8_t type, std::uint16_t width, std::uint16_t height, std::uint8_t bits, std::uint8_t descriptor ) {
			std::vector< std::uint8_t > header( 18, 0 );
			header[ 2 ]  = type;
			header[ 12 ] = static_cast< std::uint8_t >( width & 0xFF );
			header[ 13 ] = static_cast< std::uint8_t >( width >> 8 );
			header[ 14 ] = static_cast< std::uint8_t >( height & 0xFF );
			header[ 15 ] = static_cast< std::uint8_t >( height >> 8 );
			header[ 16 ] = bits;
			header[ 17 ] = descriptor;

			return header;
		}

		// an uncompressed 32-bit bottom-up 2x2 image: rows arrive bottom
		// first, pixels as BGRA, and come out top first as premultiplied RGBA.
		bool test_tga_uncompressed( ) {
			std::vector< std::uint8_t > file = tga_header( 2, 2, 2, 32, 8 );
			const std::uint8_t          pixels[]{
                // bottom row: blue opaque, white half transparent
                255, 0, 0, 255, 255, 255, 255, 128,
                // top row: red opaque, green opaque
                0, 0, 255, 255, 0, 255, 0, 255 };
			file.insert( file.end( ), std::begin( pixels ), std::end( pixels ) );

			image_t image;
			if( !decode_tga( file.data( ), file.size( ), image ) || image.m_width != 2 || image.m_height != 2 || image.m_pixels.size( ) != 16 )
				return false;

			const std::uint8_t* top    = image.m_pixels.data( );
			const std::uint8_t* bottom = image.m_pixels.data( ) + 8;
			const bool          red    = top[ 0 ] == 255 && top[ 1 ] == 0 && top[ 2 ] == 0 && top[ 3 ] == 255;
			const bool          green  = top[ 4 ] == 0 && top[ 5 ] == 255 && top[ 6 ] == 0;
			const bool          blue   = bottom[ 0 ] == 0 && bottom[ 1 ] == 0 && bottom[ 2 ] == 255;

			// white at alpha 128 premultiplies to 128.
			return red && green && blue && bottom[ 4 ] == 128 && bottom[ 7 ] == 128;
		}

		// RLE: one repeat packet of 3 grey pixels and one raw packet of 1, 24-bit,
		// top-down.
		bool test_tga_rle( ) {
			std::vector< std::uint8_t > file = tga_header( 10, 4, 1, 24, 0x20 );
			const std::uint8_t          packets[]{ 0x82, 10, 20, 30, 0x00, 1, 2, 3 };
			file.insert( file.end( ), std::begin( packets ), std::end( packets ) );

			image_t image;
			if( !decode_tga( file.data( ), file.size( ), image ) || image.m_width != 4 || image.m_height != 1 )
				return false;

			const std::uint8_t* pixels = image.m_pixels.data( );

			return pixels[ 0 ] == 30 && pixels[ 2 ] == 10 && pixels[ 3 ] == 255 && pixels[ 8 ] == 30 && pixels[ 12 ] == 3 && pixels[ 14 ] == 1;
		}

		bool test_tga_rejects( ) {
			image_t image;

			// truncated pixels, a colour-mapped file, 16-bit, an RLE run past the end.
			std::vector< std::uint8_t > truncated = tga_header( 2, 2, 2, 32, 0 );
			truncated.resize( truncated.size( ) + 10 );
			std::vector< std::uint8_t > mapped = tga_header( 1, 1, 1, 8, 0 );
			mapped.push_back( 0 );
			std::vector< std::uint8_t > sixteen = tga_header( 2, 1, 1, 16, 0 );
			sixteen.insert( sixteen.end( ), { 0, 0 } );
			std::vector< std::uint8_t > overrun = tga_header( 10, 2, 1, 24, 0 );
			overrun.insert( overrun.end( ), { 0x85, 1, 2, 3 } );

			return !decode_tga( truncated.data( ), truncated.size( ), image ) && image.m_pixels.empty( ) && !decode_tga( mapped.data( ), mapped.size( ), image ) &&
			       !decode_tga( sixteen.data( ), sixteen.size( ), image ) && !decode_tga( overrun.data( ), overrun.size( ), image ) && !decode_tga( nullptr, 0, image );
		}

		bool test_premultiply( ) {
			std::uint8_t pixels[]{ 255, 128, 0, 0, 200, 100, 50, 255, 255, 255, 255, 64 };
			premultiply_alpha( pixels, 3 );

			return pixels[ 0 ] == 0 && pixels[ 1 ] == 0 && pixels[ 4 ] == 200 && pixels[ 5 ] == 100 && pixels[ 8 ] == 64;
		}

		// the projection puts pixel centres on D3D9's whole coordinates: the
		// top-left pixel centre (0.5, 0.5) maps to (-1, 1).
		bool test_projection( ) {
			const D3DMATRIX matrix = ui_projection( 1600.0f, 900.0f );
			const auto      x      = []( const D3DMATRIX& m, float px ) {
                return px * m._11 + m._41;
			};
			const auto y = []( const D3DMATRIX& m, float py ) {
				return py * m._22 + m._42;
			};

			return std::fabs( x( matrix, 0.5f ) + 1.0f ) < 1e-5f && std::fabs( y( matrix, 0.5f ) - 1.0f ) < 1e-5f && std::fabs( x( matrix, 1600.5f ) - 1.0f ) < 1e-5f &&
			       std::fabs( y( matrix, 900.5f ) + 1.0f ) < 1e-5f && matrix._44 == 1.0f;
		}

		bool test_colour( ) {
			return to_d3d_colour( 0x11, 0x22, 0x33, 0x44 ) == 0x44112233u && to_d3d_colour( 255, 0, 0, 255 ) == 0xFFFF0000u;
		}

		bool test_keys( ) {
			return rml_key( os::key_t::a ) == Rml::Input::KI_A && rml_key( os::key_t::z ) == Rml::Input::KI_Z && rml_key( os::key_t::digit_5 ) == Rml::Input::KI_5 &&
			       rml_key( os::key_t::f12 ) == Rml::Input::KI_F12 && rml_key( os::key_t::escape ) == Rml::Input::KI_ESCAPE && rml_key( os::key_t::page_up ) == Rml::Input::KI_PRIOR &&
			       rml_key( os::key_t::unknown ) == Rml::Input::KI_UNKNOWN;
		}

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
			return os::key_from_sdl( 'a' ) == os::key_t::a && os::key_from_sdl( '7' ) == os::key_t::digit_7 && os::key_from_sdl( 27 ) == os::key_t::escape &&
			       os::key_from_sdl( 0x4000003A ) == os::key_t::f1 && os::key_from_sdl( 0x40000045 ) == os::key_t::f12 && os::key_from_sdl( 0x40000052 ) == os::key_t::up &&
			       os::key_from_sdl( 0x400000E5 ) == os::key_t::shift && os::key_from_sdl( 0x40000046 ) == os::key_t::unknown && os::key_from_sdl( 'A' ) == os::key_t::unknown;
		}

		bool test_sdl_events( ) {
			os::input_event_t events[ 8 ]{ };

			// key down 'q' with left shift and right control, for window 3.
			sdl_event_t key( 0x300, 3 );
			key.set< std::int32_t >( 20, 'q' ).set< std::uint16_t >( 24, 0x0081 );
			if( os::decode_sdl_event( key.m_bytes, 3, events, 8 ) != 1 || events[ 0 ].m_kind != os::input_kind_t::key_down || events[ 0 ].m_key != os::key_t::q ||
			    events[ 0 ].m_modifiers != ( os::modifier_shift | os::modifier_control ) )
				return false;

			// another window's event is ignored; window 0 takes any.
			if( os::decode_sdl_event( key.m_bytes, 4, events, 8 ) != 0 || os::decode_sdl_event( key.m_bytes, 0, events, 8 ) != 1 )
				return false;

			// right button at (12, 34) maps to button 1.
			sdl_event_t click( 0x401, 3 );
			click.set< std::uint8_t >( 16, 3 ).set< std::int32_t >( 20, 12 ).set< std::int32_t >( 24, 34 );
			if( os::decode_sdl_event( click.m_bytes, 3, events, 8 ) != 1 || events[ 0 ].m_kind != os::input_kind_t::mouse_down || events[ 0 ].m_button != 1 || events[ 0 ].m_x != 12 ||
			    events[ 0 ].m_y != 34 )
				return false;

			// a flipped wheel turns around.
			sdl_event_t wheel( 0x403, 3 );
			wheel.set< std::int32_t >( 20, 2 ).set< std::uint32_t >( 24, 1 );
			if( os::decode_sdl_event( wheel.m_bytes, 3, events, 8 ) != 1 || events[ 0 ].m_wheel != -2.0f )
				return false;

			// 'a', U+00E9 and U+20AC in UTF-8 give three code points.
			sdl_event_t text( 0x303, 3 );
			const char  typed[]{ "a\xC3\xA9\xE2\x82\xAC" };
			std::memcpy( text.m_bytes + 12, typed, sizeof( typed ) );
			if( os::decode_sdl_event( text.m_bytes, 3, events, 8 ) != 3 || events[ 0 ].m_character != 'a' || events[ 1 ].m_character != 0xE9 || events[ 2 ].m_character != 0x20AC )
				return false;

			// focus lost counts; other window events and unknown kinds don't.
			sdl_event_t focus( 0x200, 3 );
			focus.set< std::uint8_t >( 12, 13 );
			sdl_event_t moved( 0x200, 3 );
			moved.set< std::uint8_t >( 12, 4 );
			const sdl_event_t other( 0x700, 3 );

			return os::decode_sdl_event( focus.m_bytes, 3, events, 8 ) == 1 && events[ 0 ].m_kind == os::input_kind_t::focus_lost && os::decode_sdl_event( moved.m_bytes, 3, events, 8 ) == 0 &&
			       os::decode_sdl_event( other.m_bytes, 3, events, 8 ) == 0 && os::decode_sdl_event( nullptr, 0, events, 8 ) == 0;
		}

		bool test_dp_ratio( ) {
			return ui_dp_ratio( 900 ) == 1.0f && ui_dp_ratio( 1080 ) == 1.2f && ui_dp_ratio( 0 ) == 1.0f;
		}

		// without a device the UI accepts work and answers the game thread's
		// questions from its own bookkeeping; nothing draws.
		bool test_ui_without_device( ) {
			Ui ui;
			if( ui.available( ) || !ui.add_screen( "test", "test/test.rml" ) || ui.add_screen( "", "x.rml" ) || ui.add_screen( "x", nullptr ) )
				return false;
			if( !ui.open( "test" ) || ui.open( "test" ) || !ui.showing( "test" ) || ui.showing( "other" ) )
				return false;

			ui.close( "test" );
			if( ui.showing( "test" ) )
				return false;

			ui.open( "test" );
			ui.close_all( );
			if( ui.showing( "test" ) )
				return false;

			bool             flag{ };
			std::int32_t     number{ };
			char             text[ 8 ]{ };
			const ui_model_t model = ui.create_model( "test_model" );
			if( model == invalid_model || ui.create_model( "" ) != invalid_model )
				return false;
			if( !ui.bind_toggle( model, "flag", &flag ) || !ui.bind_integer( model, "number", &number ) || !ui.bind_text( model, "text", text, sizeof( text ) ) )
				return false;
			if( ui.bind_toggle( model, "missing", nullptr ) || ui.bind_text( model, "empty", text, 0 ) || ui.bind_integer( invalid_model, "x", &number ) )
				return false;

			// per-frame calls: no lock, no allocation, safe for unknown names.
			ui.dirty( model, "number" );
			ui.dirty( model, "unknown" );
			ui.dirty_all( model );
			ui.destroy_model( model );

			ui.set_hud_visible( false );
			if( ui.hud_visible( ) )
				return false;
			ui.set_hud_visible( true );

			return ui.add_hud_element( "timer", "hud/timer.rml" ) && ui.set_hud_element_position( "timer", 0.1f, 0.2f ) && !ui.set_hud_element_position( "timer", 1.5f, 0.0f ) &&
			       ui.set_hud_element_visible( "timer", false ) && !ui.bind_list( model, "rows", nullptr, 0, nullptr, 0, nullptr );
		}

		// bind_list checks the row layout before anything reaches RmlUi.
		bool test_ui_lists( ) {
			struct row_t {
				char         m_name[ 24 ];
				std::int32_t m_value;
				bool         m_on;
			};
			const row_t       rows[ 2 ]{ { "first", 1, true }, { "second", 2, false } };
			const std::size_t count = 2;

			const ui_field_t fields[]{
			    { "name", ui_value_t::text, offsetof( row_t, m_name ), sizeof( row_t::m_name ) },
			    { "value", ui_value_t::integer, offsetof( row_t, m_value ), 0 },
			    { "on", ui_value_t::toggle, offsetof( row_t, m_on ), 0 },
			};
			// a text field without a buffer, and one reaching past the row.
			const ui_field_t no_buffer[]{ { "name", ui_value_t::text, 0, 0 } };
			const ui_field_t past_end[]{ { "value", ui_value_t::integer, sizeof( row_t ) - 2, 0 } };

			Ui               ui;
			const ui_model_t model = ui.create_model( "list_test" );
			const bool       valid = ui.bind_list( model, "rows", fields, 3, rows, sizeof( row_t ), &count );
			const bool       rejected =
			    !ui.bind_list( model, "a", no_buffer, 1, rows, sizeof( row_t ), &count ) && !ui.bind_list( model, "b", past_end, 1, rows, sizeof( row_t ), &count ) &&
			    !ui.bind_list( model, "c", fields, 0, rows, sizeof( row_t ), &count ) && !ui.bind_list( model, "d", fields, 3, nullptr, sizeof( row_t ), &count ) &&
			    !ui.bind_list( model, "e", fields, 3, rows, sizeof( row_t ), nullptr ) && !ui.bind_list( invalid_model, "f", fields, 3, rows, sizeof( row_t ), &count );
			ui.destroy_model( model );

			return valid && rejected;
		}

		bool test_render_states( ) {
			for( int state = 0; state <= static_cast< int >( render_state_t::hook_failed ); ++state ) {
				const char* text = render_state_text( static_cast< render_state_t >( state ) );
				if( !text || !text[ 0 ] )
					return false;
			}

			RenderHook hook;

			return hook.state( ) == render_state_t::off && hook.problem( ) == nullptr && !hook.install( nullptr, nullptr ) && !hook.installed( );
		}

		constexpr test_t tests[]{
		    { "ui tga uncompressed", test_tga_uncompressed },
		    { "ui tga rle", test_tga_rle },
		    { "ui tga rejects", test_tga_rejects },
		    { "ui premultiply", test_premultiply },
		    { "ui projection", test_projection },
		    { "ui colour", test_colour },
		    { "ui keys", test_keys },
		    { "ui sdl keys", test_sdl_keys },
		    { "ui sdl events", test_sdl_events },
		    { "ui dp ratio", test_dp_ratio },
		    { "ui without device", test_ui_without_device },
		    { "ui lists", test_ui_lists },
		    { "ui render states", test_render_states },
		};
	}

	// ui tests go here, in this file only.
	test_table_t ui_tests( ) noexcept {
		return make_table( tests );
	}
}

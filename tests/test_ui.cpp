#include "render/ui_image.h"
#include "toast_stack.h"
#include "render/ui_fonts.h"
#include "render/ui_images.h"
#include "config.h"
#include "config_file.h"
#include "render/render_d3d9.h"
#include "run/attempts.h"
#include "display_format.h"
#include "hud/hud.h"
#include "hud/hud_editor.h"
#include "hud/hud_options.h"
#include "menus/menu_model.h"
#include "menus/menu_screen.h"
#include "render_hook.h"
#include "display_adjustments.h"
#include "present_path.h"
#include "game_profile.h"
#include "pattern.h"
#include "platform_signatures.h"
#include "config.h"
#include "store.h"
#include "settings/about_page.h"
#include "settings/feature_settings.h"
#include "settings/menu_sounds.h"
#include "settings/settings_keys.h"
#include "settings/settings_model.h"
#include "settings/settings_screen.h"
#include "colour.h"
#include "elements/colour_picker.h"
#include "elements/commit_field.h"
#include "elements/dropdown.h"
#include "elements/find_field.h"
#include "elements/number_steps.h"
#include "os.h"
#include "screen_fade.h"
#include "screen_input.h"
#include "elements/keep_in_view.h"
#include "elements/scroll_spy.h"

#include "store.h"
#include "test_support.h"
#include "tests.h"
#include "text.h"
#include "ui.h"
#include "user_data.h"
#include "ui_backend.h"
#include "ui_bind.h"
#include "elements/ui_list.h"
#include "ui_scale.h"
#include "ui_sounds.h"
#include "version.h"
#include "window.h"

#include <RmlUi/Core.h>
#include <RmlUi/Core/Input.h>

#include <cctype>
#include <cmath>
#include <map>
#include <cstdio>
#include <system_error>
#include <string>
#include <thread>
#include <filesystem>
#include <functional>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace p2sr::tests {
	namespace {
		// an 18-byte TGA header for width x height at bits per pixel.
		std::vector< std::uint8_t > tga_header( std::uint8_t type, std::uint16_t width, std::uint16_t height,
		                                        std::uint8_t bits, std::uint8_t descriptor ) {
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
			const std::uint8_t          pixels[]{ // bottom row: blue opaque, white half transparent
                                         255, 0, 0, 255, 255, 255, 255, 128,
                                         // top row: red opaque, green opaque
                                         0, 0, 255, 255, 0, 255, 0, 255 };
			file.insert( file.end( ), std::begin( pixels ), std::end( pixels ) );

			// decode it.
			image_t image;

			if( !decode_tga( file.data( ), file.size( ), image ) || image.m_width != 2 || image.m_height != 2 ||
			    image.m_pixels.size( ) != 16 )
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

			// the run and the raw pixel decode in order.
			image_t image;

			if( !decode_tga( file.data( ), file.size( ), image ) || image.m_width != 4 || image.m_height != 1 )
				return false;

			const std::uint8_t* pixels = image.m_pixels.data( );

			return pixels[ 0 ] == 30 && pixels[ 2 ] == 10 && pixels[ 3 ] == 255 && pixels[ 8 ] == 30 &&
			       pixels[ 12 ] == 3 && pixels[ 14 ] == 1;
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

			return !decode_tga( truncated.data( ), truncated.size( ), image ) && image.m_pixels.empty( ) &&
			       !decode_tga( mapped.data( ), mapped.size( ), image ) &&
			       !decode_tga( sixteen.data( ), sixteen.size( ), image ) &&
			       !decode_tga( overrun.data( ), overrun.size( ), image ) && !decode_tga( nullptr, 0, image );
		}

		// a back buffer's BGRX rows, with a pitch wider than the row, come
		// back from encode_png and stb_image as the same RGB: flat runs, a
		// gradient and noise, so every filter and the matches are used.
		bool test_png_encode( ) {
			constexpr std::int32_t      width  = 67;
			constexpr std::int32_t      height = 41;
			constexpr std::size_t       pitch  = width * 4 + 12;
			std::vector< std::uint8_t > bgrx( pitch * height, 0xEE );
			std::uint32_t               noise = 12345;

			for( std::int32_t y = 0; y < height; ++y ) {
				for( std::int32_t x = 0; x < width; ++x ) {
					std::uint8_t* pixel = &bgrx[ y * pitch + x * 4 ];
					noise               = noise * 1103515245u + 12345u;

					// a flat strip, then a ramp, then noise.
					const bool flat = x < 20;
					const bool ramp = x >= 20 && x < 45;

					if( flat ) {
						pixel[ 0 ] = 0x1B;
						pixel[ 1 ] = 0x17;
						pixel[ 2 ] = 0x15;
					}

					else if( ramp ) {
						pixel[ 0 ] = static_cast< std::uint8_t >( x * 5 + y );
						pixel[ 1 ] = static_cast< std::uint8_t >( y * 6 );
						pixel[ 2 ] = 200;
					}

					else {
						pixel[ 0 ] = static_cast< std::uint8_t >( noise >> 16 );
						pixel[ 1 ] = static_cast< std::uint8_t >( noise >> 8 );
						pixel[ 2 ] = static_cast< std::uint8_t >( noise >> 24 );
					}
				}
			}

			// encode it and read it back.
			const std::string png = encode_png( bgrx.data( ), width, height, pitch );
			image_t           image;

			if( !decode_png( reinterpret_cast< const std::uint8_t* >( png.data( ) ), png.size( ), image ) ||
			    image.m_width != width || image.m_height != height )
				return false;

			// every pixel comes back.
			for( std::int32_t y = 0; y < height; ++y ) {
				for( std::int32_t x = 0; x < width; ++x ) {
					const std::uint8_t* in  = &bgrx[ y * pitch + x * 4 ];
					const std::uint8_t* out = &image.m_pixels[ ( y * width + x ) * 4 ];
					if( out[ 0 ] != in[ 2 ] || out[ 1 ] != in[ 1 ] || out[ 2 ] != in[ 0 ] || out[ 3 ] != 255 )
						return false;
				}
			}

			// the flat columns deflate: the file is well under the raw size.
			return png.size( ) < static_cast< std::size_t >( width * height * 3 ) &&
			       encode_png( nullptr, width, height, pitch ).empty( ) &&
			       encode_png( bgrx.data( ), 0, height, pitch ).empty( );
		}

		// toasts: errors stay longest, and the stack rises above what reaches
		// into its column at the bottom of the screen, and nothing else.
		bool test_toast_stack( ) {
			// how long each kind stays.
			const bool times = toast_stack::seconds( toast_t::error ) == 8.0 &&
			                   toast_stack::seconds( toast_t::warning ) > toast_stack::seconds( toast_t::info ) &&
			                   toast_stack::seconds( toast_t::success ) == toast_stack::seconds( toast_t::info );

			// where the stack starts over things at the bottom of a 720p screen.
			const float dp     = 0.8f;  // 720 pixels high
			const float start  = toast_stack::margin_dp * dp;
			const float corner = toast_stack::clear( start, { 1050.0f, 560.0f, 200.0f, 128.0f }, 1280.0f, 720.0f, dp );
			const float bar    = toast_stack::clear( start, { 38.0f, 570.0f, 1204.0f, 124.0f }, 1280.0f, 720.0f, dp );
			const float left   = toast_stack::clear( start, { 20.0f, 560.0f, 200.0f, 128.0f }, 1280.0f, 720.0f, dp );
			const float middle = toast_stack::clear( start, { 1100.0f, 300.0f, 160.0f, 120.0f }, 1280.0f, 720.0f, dp );
			const float hidden = toast_stack::clear( start, { 1050.0f, 560.0f, 0.0f, 0.0f }, 1280.0f, 720.0f, dp );
			const float low    = toast_stack::clear( 300.0f, { 1050.0f, 660.0f, 200.0f, 30.0f }, 1280.0f, 720.0f, dp );

			// the main menu: the stack keeps above both the full-width
			// footer and the backdrop's caption over it.
			const float footer  = toast_stack::clear( start, { 0.0f, 668.8f, 1280.0f, 51.2f }, 1280.0f, 720.0f, dp );
			const float caption = toast_stack::clear( footer, { 1048.0f, 636.8f, 180.0f, 16.0f }, 1280.0f, 720.0f, dp );
			const bool  menu    = footer == 720.0f - 668.8f + toast_stack::clearance_dp * dp &&
			                  caption == 720.0f - 636.8f + toast_stack::clearance_dp * dp;

			// a slot refits when its toast wrapped to another line or the dp
			// changed, and not for less than half a pixel.
			const bool refits = toast_stack::refit( 47.0f, 66.0f ) && toast_stack::refit( 66.0f, 47.0f ) &&
			                    toast_stack::refit( 0.0f, 47.0f ) && !toast_stack::refit( 47.0f, 47.3f ) &&
			                    !toast_stack::refit( 47.3f, 47.0f );

			return times && corner == 720.0f - 560.0f + toast_stack::clearance_dp * dp &&
			       bar == 720.0f - 570.0f + toast_stack::clearance_dp * dp && left == start && middle == start &&
			       hidden == start && low == 300.0f && menu && refits;
		}

		// a checked-in JPEG under tests/fixtures/ui, made with Pillow: 16x16 quadrants (red, green, blue, white) at
		// 4:4:4 and 4:2:0 and as progressive, a 21x13 ramp at 4:2:0 with a restart marker after every MCU, and a
		// 9x9 greyscale image, 200 above row 4 and 100 below.
		bool decode_fixture( const char* name, image_t& image ) {
			const std::string bytes = read_text( fixture_path( ( std::string{ "fixtures/ui/" } + name ).c_str( ) ) );
			return decode_image( reinterpret_cast< const std::uint8_t* >( bytes.data( ) ), bytes.size( ), image );
		}

		// the pixel at x, y is near the expected colour (JPEG is lossy, and
		// libjpeg's IDCT and chroma upsampling differ from ours a little).
		bool pixel_near( const image_t& image, std::int32_t x, std::int32_t y, int red, int green, int blue,
		                 int tolerance ) {
			const std::uint8_t* pixel = &image.m_pixels[ ( static_cast< std::size_t >( y ) * image.m_width + x ) * 4 ];

			const bool matches = std::abs( pixel[ 0 ] - red ) <= tolerance &&
			                     std::abs( pixel[ 1 ] - green ) <= tolerance &&
			                     std::abs( pixel[ 2 ] - blue ) <= tolerance && pixel[ 3 ] == 255;
			if( !matches )
				std::printf( "  pixel %d,%d is %d %d %d, expected about %d %d %d\n", x, y, pixel[ 0 ], pixel[ 1 ],
				             pixel[ 2 ], red, green, blue );

			return matches;
		}

		bool test_jpeg_quadrants( ) {
			for( const char* name : { "quadrants_444.jpg", "quadrants_420.jpg" } ) {
				image_t image;

				if( !decode_fixture( name, image ) || image.m_width != 16 || image.m_height != 16 ||
				    image.m_pixels.size( ) != 16 * 16 * 4 )
					return false;

				if( !pixel_near( image, 3, 3, 220, 40, 40, 10 ) || !pixel_near( image, 12, 3, 40, 200, 60, 10 ) ||
				    !pixel_near( image, 3, 12, 50, 80, 230, 10 ) || !pixel_near( image, 12, 12, 240, 240, 240, 10 ) )
					return false;
			}

			return true;
		}

		bool test_jpeg_restart_and_grey( ) {
			image_t ramp;
			image_t grey;

			// expected values are Pillow's decode of the same files.
			return decode_fixture( "restart.jpg", ramp ) && ramp.m_width == 21 && ramp.m_height == 13 &&
			       pixel_near( ramp, 0, 0, 0, 2, 121, 12 ) && pixel_near( ramp, 20, 12, 239, 214, 134, 12 ) &&
			       pixel_near( ramp, 10, 6, 120, 108, 130, 12 ) && decode_fixture( "gray.jpg", grey ) &&
			       grey.m_width == 9 && grey.m_height == 9 && pixel_near( grey, 4, 1, 200, 200, 200, 6 ) &&
			       pixel_near( grey, 4, 7, 100, 100, 100, 6 );
		}

		bool test_jpeg_rejects( ) {
			image_t image;

			// progressive files are refused.
			if( decode_fixture( "progressive.jpg", image ) || !image.m_pixels.empty( ) )
				return false;

			// cut inside the tables, nothing but the start marker, and noise
			// after it; a cut inside the coded data must not read past the end.
			const std::string whole = read_text( fixture_path( "fixtures/ui/quadrants_444.jpg" ) );
			const auto*       bytes = reinterpret_cast< const std::uint8_t* >( whole.data( ) );
			std::uint8_t      noise[ 64 ]{ 0xFF, 0xD8 };

			for( std::size_t index = 2; index < sizeof( noise ); ++index )
				noise[ index ] = static_cast< std::uint8_t >( index * 37 );

			if( whole.size( ) < 300 || decode_jpeg( bytes, 100, image ) || decode_jpeg( bytes, 2, image ) ||
			    decode_jpeg( noise, sizeof( noise ), image ) || decode_jpeg( nullptr, 0, image ) )
				return false;

			// this one only has to return.
			decode_jpeg( bytes, whole.size( ) - 40, image );
			return true;
		}

		// a transform goes into the projection: identity changes nothing, a
		// translation moves the result by its offset in clip space.
		bool test_transform_projection( ) {
			const D3DMATRIX projection = ui_projection( 1600.0f, 900.0f );

			// column-major, as RmlUi stores it: the translation is in 12..14.
			float           identity[ 16 ]{ 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1 };
			const D3DMATRIX same = ui_transformed_projection( identity, projection );
			if( std::memcmp( &same, &projection, sizeof( D3DMATRIX ) ) != 0 )
				return false;

			identity[ 12 ]          = 800.0f;
			const D3DMATRIX moved   = ui_transformed_projection( identity, projection );
			const float     clip_x  = 0.5f * moved._11 + 0.5f * moved._21 + moved._41;
			const float     plain_x = 800.5f * projection._11 + projection._41;

			return std::fabs( clip_x - plain_x ) < 1e-5f;
		}

		bool test_premultiply( ) {
			std::uint8_t pixels[]{ 255, 128, 0, 0, 200, 100, 50, 255, 255, 255, 255, 64 };
			premultiply_alpha( pixels, 3 );

			return pixels[ 0 ] == 0 && pixels[ 1 ] == 0 && pixels[ 4 ] == 200 && pixels[ 5 ] == 100 &&
			       pixels[ 8 ] == 64;
		}

		// a picture made at run time: kept premultiplied under its source,
		// replaced by name, found only by its own source, and dropped.
		bool test_run_time_images( ) {
			char       source[ 48 ];
			const bool named = ui_image_source( "avatar-1", source, sizeof( source ) ) &&
			                   std::strcmp( source, "?p2sr/image/avatar-1" ) == 0 &&
			                   !ui_image_source( "a b", source, sizeof( source ) ) && source[ 0 ] == '\0' &&
			                   !ui_image_source( "", source, sizeof( source ) ) &&
			                   !ui_image_source( "avatar-1", source, 8 );

			// a bad name, size or picture adds nothing.
			const std::size_t  before = ui_image_count( );
			const std::uint8_t half[]{ 255, 255, 255, 128, 0, 0, 0, 255 };
			const std::uint8_t red[]{ 255, 0, 0, 255, 255, 0, 0, 255 };
			image_t            image;
			const bool         refused = !add_ui_image( "test-image", 0, 1, half ) &&
			                     !add_ui_image( "test image", 2, 1, half ) &&
			                     !add_ui_image( "test-image", max_ui_image_side + 1, 1, half ) &&
			                     !add_ui_image( "test-image", 2, 1, nullptr );

			// a good one is kept premultiplied.
			const bool added = add_ui_image( "test-image", 2, 1, half ) && ui_image_count( ) == before + 1 &&
			                   find_ui_image( "?p2sr/image/test-image", image ) && image.m_width == 2 &&
			                   image.m_height == 1 && image.m_pixels.size( ) == 8 && image.m_pixels[ 0 ] == 128 &&
			                   image.m_pixels[ 3 ] == 128;

			// nearest pixel goes with the picture, and with a new one.
			bool       nearest{ true };
			const bool smooth   = find_ui_image( "?p2sr/image/test-image", image, &nearest ) && !nearest;
			const bool replaced = add_ui_image( "test-image", 2, 1, red, true ) && ui_image_count( ) == before + 1 &&
			                      find_ui_image( "?p2sr/image/test-image", image, &nearest ) &&
			                      image.m_pixels[ 0 ] == 255 && image.m_pixels[ 1 ] == 0 && nearest && smooth;

			// other sources find nothing, and removing drops it.
			const bool others = !find_ui_image( "?p2sr/image/other", image ) &&
			                    !find_ui_image( "theme/icons/check.tga", image ) && !find_ui_image( nullptr, image );
			remove_ui_image( "test-image" );
			const bool removed = ui_image_count( ) == before && !find_ui_image( "?p2sr/image/test-image", image );

			return named && refused && added && replaced && others && removed;
		}

		// the scripts a name needs a fallback font for.
		bool test_font_scripts( ) {
			return missing_font_scripts( "Atlas" ) == 0 &&
			       missing_font_scripts( "Gr\xc3\xbc\xc3\x9f"
			                             "e" ) == 0 &&
			       missing_font_scripts( "\xd0\x9c\xd0\xb8\xd1\x88\xd0\xb0" ) == 0 &&
			       missing_font_scripts( "\xce\x91\xce\xb8\xce\xae\xce\xbd\xce\xb1" ) == 0 &&
			       missing_font_scripts( "\xe2\x80\x94 \xe2\x84\xa2" ) == 0 &&
			       missing_font_scripts( "\xe3\x83\x9d\xe3\x83\xbc\xe3\x82\xbf\xe3\x83\xab" ) == font_script_cjk &&
			       missing_font_scripts( "\xe4\xb8\xad\xe6\x96\x87" ) == font_script_cjk &&
			       missing_font_scripts( "\xed\x95\x9c\xea\xb5\xad" ) == font_script_hangul &&
			       missing_font_scripts( "\xd8\xb3\xd9\x84\xd8\xa7\xd9\x85" ) == font_script_other &&
			       missing_font_scripts( "Atlas \xe0\xb8\xaa \xe4\xb8\xad" ) ==
			           ( font_script_other | font_script_cjk ) &&
			       missing_font_scripts( "\xf0\x9f\x98\x80" ) == 0 &&
			       missing_font_scripts( "\xff\xfe broken \xe4" ) == 0 && missing_font_scripts( nullptr ) == 0;
		}

		// the projection puts pixel centres on D3D9's whole coordinates: the
		// top-left pixel centre (0.5, 0.5) maps to (-1, 1).
		bool test_projection( ) {
			const D3DMATRIX matrix = ui_projection( 1600.0f, 900.0f );
			const auto      x      = []( const D3DMATRIX& m, float px ) { return px * m._11 + m._41; };
			const auto      y      = []( const D3DMATRIX& m, float py ) { return py * m._22 + m._42; };

			return std::fabs( x( matrix, 0.5f ) + 1.0f ) < 1e-5f && std::fabs( y( matrix, 0.5f ) - 1.0f ) < 1e-5f &&
			       std::fabs( x( matrix, 1600.5f ) - 1.0f ) < 1e-5f &&
			       std::fabs( y( matrix, 900.5f ) + 1.0f ) < 1e-5f && matrix._44 == 1.0f;
		}

		bool test_colour( ) {
			// the world drawing's straight alpha is premultiplied for the blend.
			return to_d3d_colour( 0x11, 0x22, 0x33, 0x44 ) == 0x44112233u &&
			       to_d3d_colour( 255, 0, 0, 255 ) == 0xFFFF0000u && line_colour( 0x80FF4020u ) == 0x80802010u &&
			       line_colour( 0xFF5B9DFFu ) == 0xFF5B9DFFu && line_colour( 0x005B9DFFu ) == 0u;
		}

		bool test_label_order( ) {
			// the focused label lays out first, then the nearer ones.
			screen_label_t labels[ 4 ]{ };
			labels[ 0 ].m_depth = 900.0f;
			labels[ 1 ].m_depth = 100.0f;
			labels[ 2 ].m_depth = 2000.0f;
			labels[ 2 ].m_focus = true;
			labels[ 3 ].m_depth = 400.0f;
			std::size_t order[ 4 ]{ };
			label_order( labels, 4, order );

			return order[ 0 ] == 2 && order[ 1 ] == 1 && order[ 2 ] == 3 && order[ 3 ] == 0;
		}

		bool test_keys( ) {
			return rml_key( os::key_t::a ) == Rml::Input::KI_A && rml_key( os::key_t::z ) == Rml::Input::KI_Z &&
			       rml_key( os::key_t::digit_5 ) == Rml::Input::KI_5 &&
			       rml_key( os::key_t::f12 ) == Rml::Input::KI_F12 &&
			       rml_key( os::key_t::escape ) == Rml::Input::KI_ESCAPE &&
			       rml_key( os::key_t::page_up ) == Rml::Input::KI_PRIOR &&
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
			return os::key_from_sdl( 'a' ) == os::key_t::a && os::key_from_sdl( '7' ) == os::key_t::digit_7 &&
			       os::key_from_sdl( 27 ) == os::key_t::escape && os::key_from_sdl( 0x4000003A ) == os::key_t::f1 &&
			       os::key_from_sdl( 0x40000045 ) == os::key_t::f12 &&
			       os::key_from_sdl( 0x40000052 ) == os::key_t::up &&
			       os::key_from_sdl( 0x400000E5 ) == os::key_t::shift &&
			       os::key_from_sdl( 0x40000046 ) == os::key_t::unknown &&
			       os::key_from_sdl( 'A' ) == os::key_t::unknown;
		}

		bool sdl_keys_decode( ) {
			os::input_event_t events[ 8 ]{ };

			// key down 'q' with left shift and right control, for window 3.
			sdl_event_t key( 0x300, 3 );
			key.set< std::int32_t >( 20, 'q' ).set< std::uint16_t >( 24, 0x0081 );

			if( os::decode_sdl_event( key.m_bytes, 3, events, 8 ) != 1 ||
			    events[ 0 ].m_kind != os::input_kind_t::key_down || events[ 0 ].m_key != os::key_t::q ||
			    events[ 0 ].m_modifiers != ( os::modifier_shift | os::modifier_control ) )
				return false;

			// another window's event is ignored; window 0 takes any.
			if( os::decode_sdl_event( key.m_bytes, 4, events, 8 ) != 0 ||
			    os::decode_sdl_event( key.m_bytes, 0, events, 8 ) != 1 )
				return false;

			return true;
		}

		bool sdl_buttons_decode( ) {
			os::input_event_t events[ 8 ]{ };

			// right button at (12, 34) maps to button 1.
			sdl_event_t click( 0x401, 3 );
			click.set< std::uint8_t >( 16, 3 ).set< std::int32_t >( 20, 12 ).set< std::int32_t >( 24, 34 );

			if( os::decode_sdl_event( click.m_bytes, 3, events, 8 ) != 1 ||
			    events[ 0 ].m_kind != os::input_kind_t::mouse_down || events[ 0 ].m_button != 1 ||
			    events[ 0 ].m_x != 12 || events[ 0 ].m_y != 34 )
				return false;

			// the side buttons (SDL's 4 and 5) are buttons 3 and 4; others are dropped.
			sdl_event_t side( 0x402, 3 );
			side.set< std::uint8_t >( 16, 5 );

			if( os::decode_sdl_event( side.m_bytes, 3, events, 8 ) != 1 ||
			    events[ 0 ].m_kind != os::input_kind_t::mouse_up || events[ 0 ].m_button != 4 )
				return false;

			// and SDL's 4 is button 3.
			side.set< std::uint8_t >( 16, 4 );

			if( os::decode_sdl_event( side.m_bytes, 3, events, 8 ) != 1 || events[ 0 ].m_button != 3 )
				return false;

			// the middle button.
			side.set< std::uint8_t >( 16, 2 );

			if( os::decode_sdl_event( side.m_bytes, 3, events, 8 ) != 1 || events[ 0 ].m_button != 2 )
				return false;

			// a sixth button is dropped.
			side.set< std::uint8_t >( 16, 6 );

			if( os::decode_sdl_event( side.m_bytes, 3, events, 8 ) != 0 )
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

			if( os::decode_sdl_event( wheel.m_bytes, 3, events, 8 ) != 1 || events[ 0 ].m_wheel != -2.0f )
				return false;

			// 'a', U+00E9 and U+20AC in UTF-8 give three code points.
			sdl_event_t text( 0x303, 3 );
			const char  typed[]{ "a\xC3\xA9\xE2\x82\xAC" };
			std::memcpy( text.m_bytes + 12, typed, sizeof( typed ) );

			if( os::decode_sdl_event( text.m_bytes, 3, events, 8 ) != 3 || events[ 0 ].m_character != 'a' ||
			    events[ 1 ].m_character != 0xE9 || events[ 2 ].m_character != 0x20AC )
				return false;

			// focus lost counts; other window events and unknown kinds don't.
			sdl_event_t focus( 0x200, 3 );
			focus.set< std::uint8_t >( 12, 13 );
			sdl_event_t moved( 0x200, 3 );
			moved.set< std::uint8_t >( 12, 4 );
			const sdl_event_t other( 0x700, 3 );

			return os::decode_sdl_event( focus.m_bytes, 3, events, 8 ) == 1 &&
			       events[ 0 ].m_kind == os::input_kind_t::focus_lost &&
			       os::decode_sdl_event( moved.m_bytes, 3, events, 8 ) == 0 &&
			       os::decode_sdl_event( other.m_bytes, 3, events, 8 ) == 0 &&
			       os::decode_sdl_event( nullptr, 0, events, 8 ) == 0;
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
			const auto close_to = []( double value, double wanted ) { return std::fabs( value - wanted ) < 1e-9; };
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
			const field_action_t up = field_key( ui_key::up, true ), page = field_key( ui_key::page_down, true );
			const bool           keys = up.m_key == field_key_t::stepped && up.m_direction == 1 && !up.m_large &&
			                  page.m_direction == -1 && page.m_large &&
			                  field_key( ui_key::up, false ).m_key == field_key_t::typing &&
			                  field_key( ui_key::escape, true ).m_key == field_key_t::cancel &&
			                  field_key( ui_key::del, true ).m_key == field_key_t::typing &&
			                  field_key( ui_key::tab, true ).m_key == field_key_t::passed &&
			                  field_key( ui_key::f1, true ).m_key == field_key_t::passed;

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
			const case_t        cases[]{
                // the decade edges, both ways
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
                // typed values go to the grid of their decade
                { 0.42, 1.0, 0.5, scaled, 0.0, 1000.0, 0.01 },
                { 15.0, -1.0, 10.0, scaled, 0.0, 1000.0, 0.01 },
                { 95.0, 1.0, 100.0, scaled, 0.0, 1000.0, 0.01 },
                // negative values mirror: toward zero takes the smaller decade
                { -1.0, 1.0, -0.9, scaled, -10.0, 10.0, 0.01 },
                { -0.9, -1.0, -1.0, scaled, -10.0, 10.0, 0.01 },
                { -5.0, -1.0, -6.0, scaled, -10.0, 10.0, 0.01 },
                // whole numbers never step below 1
                { 0.0, 1.0, 1.0, scaled_steps( ), 0.0, 1000.0, 1.0 },
                { 1.0, -1.0, 0.0, scaled_steps( ), 0.0, 1000.0, 1.0 },
                { 3.0, 0.1, 4.0, scaled_steps( ), 0.0, 1000.0, 1.0 },
                // Shift is ten of the scaled step, Alt a tenth
                { 5.0, 10.0, 15.0, scaled, 0.0, 1000.0, 0.01 },
                { 50.0, -10.0, 0.0, scaled, 0.0, 1000.0, 0.01 },
                { 5.0, 0.1, 5.1, scaled, 0.0, 1000.0, 0.01 },
                { 0.5, -0.1, 0.49, scaled, 0.0, 1000.0, 0.01 },
                // the range's ends hold
                { 900.0, 1.0, 1000.0, scaled, 0.0, 1000.0, 0.01 },
                { 1000.0, 1.0, 1000.0, scaled, 0.0, 1000.0, 0.01 },
                { 0.5, -10.0, 0.25, scaled, 0.25, 1.0, 0.01 },
                // a share: sensitivity's 0.01s below 1 and 0.1s up to 10
                { 0.5, 1.0, 0.51, fine, 0.01, 20.0, 0.01 },
                { 1.0, -1.0, 0.99, fine, 0.01, 20.0, 0.01 },
                { 2.5, 1.0, 2.6, fine, 0.01, 20.0, 0.01 },
                // automatic: scaled, never more than crosses the range in 30
                { 4.0, 1.0, 5.0, step_policy_t{ }, 0.0, 1000.0, 1.0 },
                { 100.0, 1.0, 150.0, step_policy_t{ }, 0.0, 1000.0, 1.0 },
                { 1.0, 1.0, 1.05, step_policy_t{ }, 0.5, 2.0, 0.01 },
                { 3.0, 1.0, 4.0, step_policy_t{ }, 0.0, 16.0, 1.0 },
                { 12.0, 1.0, 13.0, step_policy_t{ }, 0.0, 16.0, 1.0 },
                // fixed and listed
                { 90.0, 1.0, 91.0, fixed_steps( 1.0 ), 45.0, 140.0, 1.0 },
                { 47.0, -1.0, 45.0, fixed_steps( 5.0 ), 45.0, 140.0, 1.0 },
                { 75.0, 1.0, 120.0, listed_steps( frame_rates ), 30.0, 999.0, 1.0 },
                { 75.0, -1.0, 60.0, listed_steps( frame_rates ), 30.0, 999.0, 1.0 },
                { 500.0, 1.0, 999.0, listed_steps( frame_rates ), 30.0, 999.0, 1.0 },
                { 999.0, 1.0, 999.0, listed_steps( frame_rates ), 30.0, 999.0, 1.0 },
                { 30.0, -10.0, 30.0, listed_steps( frame_rates ), 30.0, 999.0, 1.0 },
            };
			bool ok = true;

			for( const case_t& each : cases ) {
				const double to = step_number( each.m_from, each.m_steps, each.m_policy, each.m_minimum, each.m_maximum,
				                               each.m_finest );

				// on the grid: off by no more than a double's rounding.
				if( to != each.m_to && std::fabs( to - each.m_to ) > 1e-12 * std::max( 1.0, std::fabs( each.m_to ) ) ) {
					std::printf( "\n  %g by %g: %.17g, not %g", each.m_from, each.m_steps, to, each.m_to );
					ok = false;
				}
			}

			const bool presses = steps_run_ends_round( scaled );

			return ok && presses;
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

		// a screen fades in over screen_fade_seconds, eased out, and back
		// out the same way; turned round midway it starts where it is and
		// takes only the share of the time that is left to cover.
		bool screen_fades_in_and_out( ) {
			const double  length = screen_fade_seconds;
			screen_fade_t fade;

			if( fade.opacity( 0.0 ) != 0.0f || !fade.done( 0.0 ) )
				return false;

			// in from nothing, fast at first.
			fade.start( 1.0f, 10.0 );
			const float early = fade.opacity( 10.0 + length * 0.25 );

			const float half = fade.opacity( 10.0 + length * 0.5 );
			if( fade.opacity( 10.0 ) != 0.0f || fade.done( 10.0 + length * 0.5 ) || std::fabs( half - 0.75f ) > 1e-4f ||
			    early <= 0.0f || early >= half )
				return false;

			// all the way in after its time, and stays.
			if( !fade.done( 10.0 + length + 1e-9 ) || fade.opacity( 10.0 + length + 1e-9 ) != 1.0f ||
			    fade.opacity( 99.0 ) != 1.0f )
				return false;

			// closing: from 1 down to 0 in the full time.
			fade.start( 0.0f, 20.0 );

			if( fade.opacity( 20.0 ) != 1.0f || std::fabs( fade.opacity( 20.0 + length * 0.5 ) - 0.25f ) > 1e-4f ||
			    !fade.done( 20.0 + length + 1e-9 ) || fade.opacity( 20.0 + length + 1e-9 ) != 0.0f )
				return false;

			// opened again halfway through closing: from 0.25, in 0.75 of the time.
			fade.start( 1.0f, 20.0 + length * 0.5 );
			const double end = 20.0 + length * 0.5 + length * 0.75;

			// (end is a hair later: x87 and SSE round the sum differently.)
			if( std::fabs( fade.opacity( 20.0 + length * 0.5 ) - 0.25f ) > 1e-4f || fade.done( end - 1e-6 ) ||
			    !fade.done( end + 1e-9 ) || fade.opacity( end + 1e-9 ) != 1.0f )
				return false;

			return true;
		}

		// a fade left behind by a page switch, and one shown at once.
		bool screen_fade_switches_pages( ) {
			const double  length = screen_fade_seconds;
			screen_fade_t fade;
			fade.start( 1.0f, 10.0 );

			// a fade to where it already is ends at once.
			fade.start( 1.0f, 30.0 );
			const bool still = fade.done( 30.0 ) && fade.opacity( 30.0 ) == 1.0f;

			// a page left in its screen group is held at what it showed while the next one fades in over it, from when
			// the next is shown (here 50 ms later, as a big page takes), then it is gone; opened again meanwhile, it
			// is whole at once.
			screen_fade_t next;
			const double  shown = 40.0 + 0.05;
			fade.start( 0.0f, 40.0 );
			fade.hold( fade.opacity( 40.0 ), shown );
			next.start( 1.0f, shown );

			for( const double share : { 0.0, 0.3, 0.6, 0.99 } ) {
				if( fade.done( shown + length * share ) || fade.opacity( shown + length * share ) != 1.0f )
					return false;
			}

			// once the next one is in, the old one is gone.
			const double crossed = shown + length + 1e-9;
			const bool   swapped = fade.done( crossed ) && next.done( crossed ) && next.opacity( crossed ) == 1.0f;

			// opened again while held.
			fade.hold( fade.opacity( 50.0 ), 50.0 );
			fade.start( 1.0f, 50.0 + length * 0.5 );

			// shown at once, even halfway through a fade out (p2sr-open="instant").
			next.start( 0.0f, 60.0 );
			next.settle( 1.0f, 60.0 + length * 0.5 );

			return still && swapped && fade.done( 50.0 + length * 0.5 ) && next.done( 60.0 + length * 0.5 ) &&
			       next.opacity( 60.0 + length * 0.5 ) == 1.0f && length >= 0.1 && length <= 0.15;
		}

		bool test_screen_fade( ) {
			return screen_fades_in_and_out( ) && screen_fade_switches_pages( );
		}

		bool test_dp_ratio( ) {
			// Auto: the height / 1080, so 1 at 1080p and 1.33 at 1440p, down
			// to 0.8 below, never under 900 dp of height. a chosen
			// percent stands in for Auto within the same limit.
			const auto close = []( float a, float b ) { return a > b - 0.001f && a < b + 0.001f; };
			const bool automatic =
			    close( ui_scale_for( 1080.0f, 0 ), 1.0f ) && close( ui_scale_for( 1440.0f, 0 ), 4.0f / 3.0f ) &&
			    close( ui_scale_for( 2160.0f, 0 ), 2.0f ) && close( ui_scale_for( 720.0f, 0 ), 0.8f ) &&
			    close( ui_scale_for( 768.0f, 0 ), 0.8f ) && close( ui_scale_for( 600.0f, 0 ), 600.0f / 900.0f ) &&
			    close( ui_scale_for( 0.0f, 0 ), 1.0f );
			const bool chosen = close( ui_scale_for( 1440.0f, 125 ), 1.25f ) &&
			                    close( ui_scale_for( 1080.0f, 150 ), 1.2f ) &&
			                    close( ui_scale_for( 1080.0f, 80 ), 0.8f );

			return automatic && chosen && close( ui_dp_ratio( 1080.0f ), 1.0f );
		}

		// the HUD keeps the height / 900 it always had, whatever the
		// Interface scale, so players' HUD layouts and sizes don't change.
		bool test_hud_dp_ratio( ) {
			const auto close = []( float a, float b ) { return a > b - 0.001f && a < b + 0.001f; };
			bool       ok    = true;

			for( const std::int32_t percent : { 0, 80, 150 } ) {
				ui_scale_percent.store( percent );
				ok = ok && close( ui_hud_dp_ratio( 900.0f ), 1.0f ) && close( ui_hud_dp_ratio( 1080.0f ), 1.2f ) &&
				     close( ui_hud_dp_ratio( 1440.0f ), 1.6f ) && close( ui_hud_dp_ratio( 720.0f ), 0.8f ) &&
				     close( ui_hud_dp_ratio( 0.0f ), 1.0f );
			}

			ui_scale_percent.store( 0 );
			return ok;
		}

		bool deviceless_screens( Ui& ui ) {
			// screens register once each, with a name and a document.
			if( ui.available( ) || !ui.add_screen( "test", "test/test.rml" ) || ui.add_screen( "", "x.rml" ) ||
			    ui.add_screen( "x", nullptr ) )
				return false;

			// opening and closing are remembered.
			if( !ui.open( "test" ) || ui.open( "test" ) || !ui.showing( "test" ) || ui.showing( "other" ) )
				return false;

			ui.close( "test" );

			if( ui.showing( "test" ) )
				return false;

			ui.open( "test" );
			ui.close_all( );

			if( ui.showing( "test" ) )
				return false;

			return true;
		}

		bool deviceless_models( Ui& ui, ui_model_t& model ) {
			bool         flag{ };
			std::int32_t number{ };
			char         text[ 8 ]{ };

			// a model and its values bind; bad names and buffers don't.
			model = ui.create_model( "test_model" );
			if( model == invalid_model || ui.create_model( "" ) != invalid_model )
				return false;

			if( !ui.bind_toggle( model, "flag", &flag ) || !ui.bind_integer( model, "number", &number ) ||
			    !ui.bind_text( model, "text", text, sizeof( text ) ) )
				return false;

			if( ui.bind_toggle( model, "missing", nullptr ) || ui.bind_text( model, "empty", text, 0 ) ||
			    ui.bind_integer( invalid_model, "x", &number ) )
				return false;

			// per-frame calls: no lock, no allocation, safe for unknown names.
			ui.dirty( model, "number" );
			ui.dirty( model, "unknown" );
			ui.dirty_all( model );
			ui.destroy_model( model );

			// a model destroyed before any device built it frees its slot at
			// once, so more come and go than there are slots.
			for( int round = 0; round < 200; ++round ) {
				const ui_model_t again = ui.create_model( "test_again" );
				if( again == invalid_model || !ui.bind_toggle( again, "flag", &flag ) )
					return false;

				ui.destroy_model( again );
			}

			return true;
		}

		bool deviceless_styles( Ui& ui ) {
			ui.set_hud_visible( false );

			if( ui.hud_visible( ) )
				return false;

			ui.set_hud_visible( true );

			// stylesheets and fonts are queued like everything else; removing
			// one that was never added is harmless.
			if( !ui.add_stylesheet( "test_theme", "/mods/test/theme.rcss" ) || ui.add_stylesheet( "", "theme.rcss" ) ||
			    ui.add_stylesheet( "test_theme", nullptr ) || !ui.add_font( "/mods/test/font.ttf" ) ||
			    ui.add_font( "" ) )
				return false;

			ui.remove_stylesheet( "test_theme" );
			ui.remove_stylesheet( "never_added" );
			ui.remove_stylesheet( nullptr );

			return true;
		}

		// model is the destroyed one.
		bool deviceless_hud_elements( Ui& ui, ui_model_t model ) {
			// a HUD element is placed and hidden by its name.
			const bool hud = ui.add_hud_element( "timer", "hud/timer.rml" ) &&
			                 ui.set_hud_element_position( "timer", 0.1f, 0.2f ) &&
			                 !ui.set_hud_element_position( "timer", 1.5f, 0.0f ) &&
			                 ui.set_hud_element_visible( "timer", false ) &&
			                 !ui.bind_list( model, "rows", nullptr, 0, nullptr, 0, nullptr );

			// the HUD's style: only for an element this Ui added, with a
			// scale from 0.25 to 4 and an opacity from 0 to 1; none once removed.
			const float not_a_number = std::nanf( "" );
			const bool  styled       = ui.set_hud_element_style( "timer", 1.5f, 0.5f, false ) &&
			                    ui.set_hud_element_style( "timer", 0.25f, 0.0f, true ) &&
			                    ui.set_hud_element_style( "timer", 4.0f, 1.0f, true ) &&
			                    !ui.set_hud_element_style( "unknown", 1.0f, 1.0f, true ) &&
			                    !ui.set_hud_element_style( nullptr, 1.0f, 1.0f, true ) &&
			                    !ui.set_hud_element_style( "timer", 0.2f, 1.0f, true ) &&
			                    !ui.set_hud_element_style( "timer", 4.5f, 1.0f, true ) &&
			                    !ui.set_hud_element_style( "timer", 1.0f, -0.1f, true ) &&
			                    !ui.set_hud_element_style( "timer", 1.0f, 1.1f, true ) &&
			                    !ui.set_hud_element_style( "timer", not_a_number, 1.0f, true ) &&
			                    !ui.set_hud_element_style( "timer", 1.0f, not_a_number, true );
			ui.remove_hud_element( "timer" );
			const bool removed = !ui.set_hud_element_style( "timer", 1.0f, 1.0f, true );

			return hud && styled && removed;
		}

		// without a device the UI accepts work and answers the game thread's
		// questions from its own bookkeeping; nothing draws.
		bool test_ui_without_device( ) {
			Ui         ui;
			ui_model_t model{ };

			return deviceless_screens( ui ) && deviceless_models( ui, model ) && deviceless_styles( ui ) &&
			       deviceless_hud_elements( ui, model );
		}

		// what a bound event's callback was handed, and on which thread.
		struct event_log_t {
			std::uint32_t              m_threads[ 8 ]{ };
			std::vector< std::string > m_calls;  // "name:first,second"
			std::size_t                m_count{ };
		};

		void log_event( void* context, const char* const* arguments, std::size_t count ) {
			auto&       seen = *static_cast< event_log_t* >( context );
			std::string call = count > 0 ? arguments[ 0 ] : "";

			for( std::size_t index = 1; index < count; ++index )
				call += ( index == 1 ? ":" : "," ) + std::string( arguments[ index ] );

			if( seen.m_count < 8 )
				seen.m_threads[ seen.m_count ] = os::current_thread_id( );

			++seen.m_count;
			seen.m_calls.push_back( call );
		}

		// one entry per screen id: adding it again replaces it (the old document dropped), removing erases it and an
		// unknown id changes nothing. Ui forgets a removed screen as open and queues the removal for the backend.
		bool test_ui_screen_entries( ) {
			struct entry_t {
				std::string m_id;
				std::string m_document;
			};

			// the entry list itself.
			std::vector< entry_t >     screens;
			std::vector< std::string > dropped;
			const auto                 drop = [ & ]( entry_t& entry ) { dropped.push_back( entry.m_document ); };
			put_screen( screens, entry_t{ "mod_panel", "old.rml" }, drop );
			put_screen( screens, entry_t{ "settings", "settings.rml" }, drop );
			put_screen( screens, entry_t{ "mod_panel", "new.rml" }, drop );
			const bool replaced = screens.size( ) == 2 && screens[ 0 ].m_document == "new.rml" &&
			                      dropped == std::vector< std::string >{ "old.rml" };
			const bool removed = erase_screen( screens, "mod_panel", drop ) && screens.size( ) == 1 &&
			                     screens[ 0 ].m_id == "settings" &&
			                     dropped == std::vector< std::string >{ "old.rml", "new.rml" } &&
			                     !erase_screen( screens, "mod_panel", drop ) && dropped.size( ) == 2;

			// then through Ui, up to what the backend is sent.
			Ui                ui;
			const std::size_t mark = UiBackend::instance( ).queued_commands( ).size( );
			const bool opened      = ui.add_screen( "test_removed", "screens/none.rml" ) && ui.open( "test_removed" ) &&
			                    ui.showing( "test_removed" );
			const bool gone = ui.remove_screen( "test_removed" ) && !ui.showing( "test_removed" ) &&
			                  !ui.remove_screen( "" ) && !ui.remove_screen( nullptr );
			const auto queued = UiBackend::instance( ).queued_commands( );
			const bool sent   = queued.size( ) > mark && queued.back( ).first == ui_command_t::kind_t::remove_screen &&
			                  queued.back( ).second == "test_removed";

			return replaced && removed && opened && gone && sent;
		}

		// a screen to load ahead is queued for the backend by its id.
		bool test_ui_preload_queued( ) {
			UiBackend& backend = UiBackend::instance( );
			backend.preload( "settings" );
			backend.preload( nullptr );
			const auto queued = backend.queued_commands( );

			return queued.size( ) >= 2 && queued[ queued.size( ) - 2 ].first == ui_command_t::kind_t::preload &&
			       queued[ queued.size( ) - 2 ].second == "settings" &&
			       queued.back( ).first == ui_command_t::kind_t::preload && queued.back( ).second.empty( );
		}

		// what the presenting thread does: a toggle, a move and a close.
		void raise_three( UiBackend& backend, const ui_event_binding_t& binding, bool& raised ) {
			const char* toggle[]{ "toggle", "3.000000" };
			const char* move[]{ "move", "2", "-1" };
			const char* close[]{ "close" };
			raised = backend.raise_event( binding, toggle, 2, false ) &&
			         backend.raise_event( binding, move, 3, false ) && backend.raise_event( binding, close, 1, false );
		}

		// a screen's events are raised where RmlUi takes input (the
		// thread that presents) and run on the thread that drains them (the
		// game thread), oldest first, with their arguments copied.
		bool test_ui_events_cross_thread( ) {
			Ui               ui;
			UiBackend&       backend = UiBackend::instance( );
			const ui_model_t model   = ui.create_model( "test_events" );
			event_log_t      seen;

			// raise three events from another thread.
			if( model == invalid_model || backend.run_events( ) != 0 )
				return false;

			const ui_event_binding_t binding{ &log_event, &seen, model, backend.model_generation( model ) };
			bool                     raised{ };
			std::thread presenting{ raise_three, std::ref( backend ), std::cref( binding ), std::ref( raised ) };
			presenting.join( );

			// nothing runs until the game thread drains, then all of it, once.
			const bool          waited = seen.m_count == 0;
			const std::uint32_t game   = os::current_thread_id( );
			const bool          ran    = backend.run_events( ) == 3 && backend.run_events( ) == 0;
			ui.destroy_model( model );

			return raised && waited && ran &&
			       seen.m_calls == std::vector< std::string >{ "toggle:3.000000", "move:2,-1", "close" } &&
			       seen.m_threads[ 0 ] == game && seen.m_threads[ 1 ] == game && seen.m_threads[ 2 ] == game;
		}

		// a destroyed model's events still queued never run: its owner may
		// have freed their context. a new model in its slot gets its own.
		bool test_ui_events_destroyed_model( ) {
			Ui               ui;
			UiBackend&       backend = UiBackend::instance( );
			const ui_model_t model   = ui.create_model( "test_events" );
			event_log_t      seen;
			const char*      arguments[]{ "click" };

			// queue an event, then destroy its model.
			if( model == invalid_model ||
			    !backend.raise_event( { &log_event, &seen, model, backend.model_generation( model ) }, arguments, 1,
			                          true ) )
				return false;

			ui.destroy_model( model );
			const bool dropped = backend.run_events( ) == 0 && seen.m_count == 0;

			// a new model in the slot runs its own.
			const ui_model_t again = ui.create_model( "test_events" );
			const bool       fresh = again != invalid_model &&
			                   backend.raise_event( { &log_event, &seen, again, backend.model_generation( again ) },
			                                        arguments, 1, false ) &&
			                   backend.run_events( ) == 1 && seen.m_count == 1;
			ui.destroy_model( again );

			return dropped && fresh;
		}

		// the queue is fixed: past its capacity an event is refused (and
		// counted), never allocated; once drained it takes events again.
		bool test_ui_events_capacity( ) {
			Ui                  ui;
			UiBackend&          backend = UiBackend::instance( );
			const ui_model_t    model   = ui.create_model( "test_events" );
			event_log_t         seen;
			const std::uint32_t warnings = backend.warnings( );

			if( model == invalid_model )
				return false;

			// fill the queue to its capacity.
			const ui_event_binding_t binding{ &log_event, &seen, model, backend.model_generation( model ) };
			bool                     filled = true;

			for( std::size_t index = 0; index < UiBackend::event_capacity; ++index ) {
				const std::string number = std::to_string( index );
				const char*       arguments[]{ number.c_str( ) };
				filled = filled && backend.raise_event( binding, arguments, 1, false );
			}

			// one more is refused, and it takes events again once drained.
			const char* extra[]{ "extra" };
			const bool  refused = !backend.raise_event( binding, extra, 1, false ) &&
			                     backend.warnings( ) == warnings + 1;
			const bool drained = backend.run_events( ) == UiBackend::event_capacity && seen.m_calls.front( ) == "0" &&
			                     seen.m_calls.back( ) == std::to_string( UiBackend::event_capacity - 1 );
			const bool again = backend.raise_event( binding, extra, 1, false ) && backend.run_events( ) == 1 &&
			                   seen.m_calls.back( ) == "extra";
			ui.destroy_model( model );

			return filled && refused && drained && again;
		}

		// arguments are copied in whole up to what an event holds: more are
		// dropped, and text past its room is cut at a whole UTF-8 character.
		bool test_ui_event_arguments( ) {
			// missing arguments read as empty.
			ui_event_t  event{ };
			const char* none[]{ nullptr, "" };
			const char* out[ ui_event_t::max_arguments ]{ };
			event.set_arguments( none, 2 );

			if( event.arguments( out ) != 2 || std::strcmp( out[ 0 ], "" ) != 0 || std::strcmp( out[ 1 ], "" ) != 0 )
				return false;

			// arguments past the most it holds are dropped.
			const char* many[]{ "0", "1", "2", "3", "4", "5", "6", "7", "8", "9" };
			event.set_arguments( many, 10 );

			if( event.arguments( out ) != ui_event_t::max_arguments || std::strcmp( out[ 7 ], "7" ) != 0 )
				return false;

			// a value that fills the text up to one "é" over its end, then one more argument.
			std::string long_text( ui_event_t::text_capacity - 2, 'a' );
			long_text += "\xC3\xA9";
			const char* full[]{ long_text.c_str( ), "after" };
			event.set_arguments( full, 2 );

			return event.arguments( out ) == 2 && std::strlen( out[ 0 ] ) == ui_event_t::text_capacity - 2 &&
			       std::strcmp( out[ 1 ], "" ) == 0;
		}

		// what RmlUi's file names open: the UI folder, absolute paths and the
		// theme from anywhere, including the form RmlUi passes for a link.
		bool test_ui_file_paths( ) {
			const std::string root = "C:/p2sr/ui/";

			return ui_file_path( root, "test/test.rml" ) == "C:/p2sr/ui/test/test.rml" &&
			       ui_file_path( root, "theme/fonts/Inter-Regular.ttf" ) ==
			           "C:/p2sr/ui/theme/fonts/Inter-Regular.ttf" &&
			       ui_file_path( root, "D:/mods/hud_theme/big_timer.rml" ) == "D:/mods/hud_theme/big_timer.rml" &&
			       ui_file_path( root, "/home/me/mods/hud_theme/big_timer.rml" ) ==
			           "/home/me/mods/hud_theme/big_timer.rml" &&
			       ui_file_path( root, "/p2sr/theme/hud.rml" ) == "C:/p2sr/ui/theme/hud.rml" &&
			       ui_file_path( root, "p2sr/theme/theme.rcss" ) == "C:/p2sr/ui/theme/theme.rcss" &&
			       ui_file_path( root, "/p2sr/theme/icons/check.tga" ) == "C:/p2sr/ui/theme/icons/check.tga" &&
			       ui_file_path( root, "/p2sr/themes/x.rcss" ) == "/p2sr/themes/x.rcss";
		}

		// bind_list checks the row layout before anything reaches RmlUi.
		bool test_ui_lists( ) {
			struct row_t {
				char         m_name[ 24 ];
				std::int32_t m_value;
				bool         m_on;
			};

			// a good layout for these rows.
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

			// only the good one binds.
			Ui               ui;
			const ui_model_t model    = ui.create_model( "list_test" );
			const bool       valid    = ui.bind_list( model, "rows", fields, 3, rows, sizeof( row_t ), &count );
			const bool       rejected = !ui.bind_list( model, "a", no_buffer, 1, rows, sizeof( row_t ), &count ) &&
			                      !ui.bind_list( model, "b", past_end, 1, rows, sizeof( row_t ), &count ) &&
			                      !ui.bind_list( model, "c", fields, 0, rows, sizeof( row_t ), &count ) &&
			                      !ui.bind_list( model, "d", fields, 3, nullptr, sizeof( row_t ), &count ) &&
			                      !ui.bind_list( model, "e", fields, 3, rows, sizeof( row_t ), nullptr ) &&
			                      !ui.bind_list( invalid_model, "f", fields, 3, rows, sizeof( row_t ), &count );
			ui.destroy_model( model );

			return valid && rejected;
		}

		// model_binder_t queues each value, list and event once, and nothing
		// more after the first one the UI refuses.
		bool test_ui_model_binder( ) {
			struct row_t {
				std::int32_t m_value;
			};

			const row_t       rows[ 2 ]{ { 1 }, { 2 } };
			const std::size_t count = 2;
			const ui_field_t  fields[]{ { "value", ui_value_t::integer, offsetof( row_t, m_value ), 0 } };
			bool              toggle{ };
			std::int32_t      integer{ };
			float             decimal{ };
			char              text[ 8 ]{ };

			// bind one of each.
			Ui             ui;
			model_binder_t bind{ ui, ui.create_model( "binder_test" ) };
			bind.value( "binder_toggle", toggle );
			bind.value( "binder_integer", integer );
			bind.value( "binder_decimal", decimal );
			bind.value( "binder_text", text );
			bind.list( "binder_rows", fields, rows, count );
			bind.event( "binder_event", []( void*, const char* const*, std::size_t ) {} );
			bind.also( true );
			const bool bound = bind.m_bound;

			// a refused name stops everything after it.
			bind.value( "", toggle );
			const bool refused = !bind.m_bound;
			bind.value( "binder_late", integer );
			bind.also( true );

			// what reached the backend, in order.
			std::vector< std::string > names;

			for( const auto& [ kind, name ] : UiBackend::instance( ).queued_commands( ) )
				if( name.rfind( "binder_", 0 ) == 0 && kind != ui_command_t::kind_t::create_model )
					names.push_back( name );

			ui.destroy_model( bind.m_model );

			const std::vector< std::string > expected{ "binder_toggle", "binder_integer", "binder_decimal",
			                                           "binder_text",   "binder_rows",    "binder_event" };

			return bound && refused && !bind.m_bound && names == expected;
		}

		// an event bound to a method calls it, with the first argument when
		// the method takes a number, and not at all without that number.
		bool test_ui_model_binder_method( ) {
			struct screen_t {
				std::int32_t m_key{ };
				int          m_closed{ };

				void key( std::int32_t key ) {
					m_key = key;
				}

				bool close( ) {
					return ++m_closed > 0;
				}
			};

			// a key with its number, one without, and a method that takes none.
			screen_t          screen;
			const char* const key[]{ "27" };
			model_binder_t::run< &screen_t::key >( &screen, key, 1 );
			model_binder_t::run< &screen_t::key >( &screen, nullptr, 0 );
			model_binder_t::run< &screen_t::close >( &screen, nullptr, 0 );

			return screen.m_key == 27 && screen.m_closed == 1;
		}

		// counts RmlUi's complaints about reads past a list.
		struct list_log_t final : Rml::SystemInterface {
			int m_misses{ };

			double GetElapsedTime( ) override {
				return 0.0;
			}

			bool LogMessage( Rml::Log::Type, const Rml::String& message ) override {
				if( message.find( "out of range" ) != Rml::String::npos ||
				    message.find( "Could not get value" ) != Rml::String::npos )
					++m_misses;

				return true;
			}
		};

		struct list_render_t final : Rml::RenderInterface {
			Rml::CompiledGeometryHandle CompileGeometry( Rml::Span< const Rml::Vertex >,
			                                             Rml::Span< const int > ) override {
				return 1;
			}

			void RenderGeometry( Rml::CompiledGeometryHandle, Rml::Vector2f, Rml::TextureHandle ) override {
			}

			void ReleaseGeometry( Rml::CompiledGeometryHandle ) override {
			}

			Rml::TextureHandle LoadTexture( Rml::Vector2i&, const Rml::String& ) override {
				return 0;
			}

			Rml::TextureHandle GenerateTexture( Rml::Span< const Rml::byte >, Rml::Vector2i ) override {
				return 1;
			}

			void ReleaseTexture( Rml::TextureHandle ) override {
			}

			void EnableScissorRegion( bool ) override {
			}

			void SetScissorRegion( Rml::Rectanglei ) override {
			}
		};

		struct shrink_row_t {
			std::int32_t m_index;
			char         m_name[ 8 ];
		};

		// what the list did as it was shown and cut down to one row.
		struct shrink_result_t {
			bool m_shown{ };
			bool m_shrunk{ };
			bool m_quiet{ };
			bool m_guarded{ };
		};

		shrink_result_t shrink_list( Rml::Context& context, UiListDefinition& list, std::size_t& count,
		                             list_log_t& log ) {
			shrink_result_t out{ };

			Rml::DataModelConstructor constructor = context.CreateDataModel( "list" );
			if( !constructor || !constructor.BindCustomDataVariable( "rows", Rml::DataVariable( &list, &list ) ) )
				return out;

			// one paragraph per row, reading several of its members.
			Rml::DataModelHandle  handle = constructor.GetModelHandle( );
			Rml::ElementDocument* document =
			    context.LoadDocumentFromMemory( "<rml><body data-model=\"list\"><div id=\"rows\"><p "
			                                    "data-for=\"row : rows\" data-attr-data-index=\"row.index\" "
			                                    "data-class-odd=\"row.index % 2 == 1\" data-if=\"row.index >= "
			                                    "0\">{{ row.name }}</p></div></body></rml>" );

			Rml::Element* parent = document ? document->GetElementById( "rows" ) : nullptr;
			if( parent ) {
				document->Show( );
				context.Update( );

				// data-for keeps its own hidden element among the rows.
				out.m_shown = parent->GetNumChildren( ) == 11 && log.m_misses == 0;

				// cut to one row: the others go, and nothing reads past the end.
				count = 1;
				handle.DirtyVariable( "rows" );
				context.Update( );
				context.Update( );
				out.m_shrunk = parent->GetNumChildren( ) == 2;
				out.m_quiet  = log.m_misses == 0;

				// past every row RmlUi was told about is still a mistake.
				out.m_guarded = !list.Child( nullptr, Rml::DataAddressEntry( 5 ) ) && log.m_misses == 1;
			}

			if( document )
				document->Close( );

			return out;
		}

		// a list that gets shorter (a search, a filter) drops rows without RmlUi reading past the producer's: the
		// views on the repeated element update level with data-for, so they can read a dropped row first, as blank.
		bool test_ui_list_shrinks( ) {
			// ten rows in a list.
			shrink_row_t rows[ 10 ]{ };
			std::size_t  count = 10;

			for( std::int32_t index = 0; index < 10; ++index ) {
				rows[ index ].m_index = index;
				std::snprintf( rows[ index ].m_name, sizeof( rows[ index ].m_name ), "row %d",
				               static_cast< int >( index ) );
			}

			// RmlUi with a log that counts reads past the list.
			list_log_t    log;
			list_render_t render;
			Rml::SetSystemInterface( &log );
			Rml::SetRenderInterface( &render );

			if( !Rml::Initialise( ) )
				return false;

			// describe a row to RmlUi.
			Rml::Context*    context = Rml::CreateContext( "list_shrinks", { 640, 360 } );
			UiListDefinition list{ rows, sizeof( shrink_row_t ), &count };
			list.m_row.m_members.push_back( { "index", offsetof( shrink_row_t, m_index ),
			                                  std::make_unique< UiFieldDefinition >( ui_value_t::integer, 0 ) } );
			list.m_row.m_members.push_back(
			    { "name", offsetof( shrink_row_t, m_name ),
			      std::make_unique< UiFieldDefinition >( ui_value_t::text, sizeof( shrink_row_t::m_name ) ) } );

			const shrink_result_t result = context ? shrink_list( *context, list, count, log ) : shrink_result_t{ };

			Rml::RemoveContext( "list_shrinks" );
			Rml::Shutdown( );

			const bool all = result.m_shown && result.m_shrunk && result.m_quiet && result.m_guarded;
			if( !all )
				std::printf( "\n  shown=%d shrunk=%d quiet=%d (%d misses) guarded=%d\n", result.m_shown,
				             result.m_shrunk, result.m_quiet, log.m_misses, result.m_guarded );

			return all;
		}

		// the RmlUi patch (third_party/rmlui/P2SR_PATCHES.md): an element that leaves finds its data views at once. a
		// long list goes faster than it was made; walking every view for every element took far longer.
		bool test_ui_long_list_closes( ) {
			constexpr std::size_t       row_count{ 6000 };
			std::vector< shrink_row_t > rows( row_count );
			std::size_t                 count = row_count;

			list_log_t    log;
			list_render_t render;
			Rml::SetSystemInterface( &log );
			Rml::SetRenderInterface( &render );

			if( !Rml::Initialise( ) )
				return false;

			// describe a row to RmlUi.
			UiListDefinition list{ rows.data( ), sizeof( shrink_row_t ), &count };
			list.m_row.m_members.push_back( { "index", offsetof( shrink_row_t, m_index ),
			                                  std::make_unique< UiFieldDefinition >( ui_value_t::integer, 0 ) } );

			Rml::Context*             context     = Rml::CreateContext( "long_list", { 640, 360 } );
			Rml::DataModelConstructor constructor = context->CreateDataModel( "list" );
			constructor.BindCustomDataVariable( "rows", Rml::DataVariable( &list, &list ) );

			// make it.
			const auto            start    = std::chrono::steady_clock::now( );
			Rml::ElementDocument* document = context->LoadDocumentFromMemory(
			    "<rml><body data-model=\"list\"><div id=\"rows\"><p data-for=\"row : rows\" "
			    "data-class-odd=\"row.index == 1\" data-class-even=\"row.index == 2\"></p></div></body></rml>" );

			document->Show( );
			context->Update( );

			const auto made     = std::chrono::steady_clock::now( );
			const bool complete = document->GetElementById( "rows" )->GetNumChildren( ) == row_count + 1;

			// and close it.
			Rml::Shutdown( );
			const auto closed = std::chrono::steady_clock::now( );

			const auto milliseconds = []( auto time ) { return std::chrono::duration< double, std::milli >( time ); };
			const bool faster       = closed - made < made - start;

			if( !complete || !faster )
				std::printf( "\n  complete=%d made in %.0f ms, closed in %.0f ms\n", complete,
				             milliseconds( made - start ).count( ), milliseconds( closed - made ).count( ) );

			return complete && faster;
		}

		// a hidden document costs nothing a frame: a change made in it
		// while hidden waits, and is applied on the frame it's shown again.
		bool test_ui_hidden_document_idle( ) {
			// a document whose row turns opaque with a class.
			list_log_t    log;
			list_render_t render;
			Rml::SetSystemInterface( &log );
			Rml::SetRenderInterface( &render );

			if( !Rml::Initialise( ) )
				return false;

			bool                  shown = false, idle = false, caught_up = false;
			Rml::Context*         context = Rml::CreateContext( "hidden_idle", { 640, 360 } );
			Rml::ElementDocument* document =
			    context ? context->LoadDocumentFromMemory(
			                  "<rml><head><style>p { opacity: 0.5; } p.on { opacity: 1; }</style></head>"
			                  "<body><p id=\"row\">row</p></body></rml>" )
			            : nullptr;

			Rml::Element* row = document ? document->GetElementById( "row" ) : nullptr;
			if( row ) {
				document->Show( );
				context->Update( );
				shown = row->GetComputedValues( ).opacity( ) == 0.5f;

				// a change while hidden waits.
				document->Hide( );
				context->Update( );
				row->SetClass( "on", true );
				context->Update( );
				idle = row->GetComputedValues( ).opacity( ) == 0.5f;

				// and applies once shown.
				document->Show( );
				context->Update( );
				caught_up = row->GetComputedValues( ).opacity( ) == 1.0f;
			}

			if( document )
				document->Close( );

			Rml::RemoveContext( "hidden_idle" );
			Rml::Shutdown( );

			if( !( shown && idle && caught_up ) )
				std::printf( "\n  shown=%d idle=%d caught_up=%d\n", shown, idle, caught_up );

			return shown && idle && caught_up;
		}

		// Element::IsLayoutDirty is protected; a pointer to it taken through
		// a derived class can be called on any element.
		struct layout_probe_t : Rml::Element {
			static bool dirty( Rml::Element* element ) {
				return ( element->*( &layout_probe_t::IsLayoutDirty ) )( );
			}
		};

		// the RmlUi patch (third_party/rmlui/P2SR_PATCHES.md): a one-line text that changes into one of the same
		// width keeps its layout, as a monospaced timer does on every tick; any other change lays out again.
		bool test_ui_text_keeps_layout( ) {
			list_log_t    log;
			list_render_t render;
			Rml::SetSystemInterface( &log );
			Rml::SetRenderInterface( &render );

			if( !Rml::Initialise( ) )
				return false;

			bool kept = false, shown = false, wider = false, spaced = false, laid_out = false;

			// a line of monospaced text.
			if( Rml::LoadFontFace( fixture_path( "../src/ui/theme/fonts/JetBrainsMono-Medium.ttf" ) ) ) {
				Rml::Context*         context = Rml::CreateContext( "text_layout", { 640, 360 } );
				Rml::ElementDocument* document =
				    context
				        ? context->LoadDocumentFromMemory( "<rml><head><style>body { font-family: \"JetBrains Mono\"; "
				                                           "font-weight: 500; font-size: 20px; }</style></head>"
				                                           "<body><span id=\"time\">12.34</span></body></rml>" )
				        : nullptr;
				Rml::Element* span = document ? document->GetElementById( "time" ) : nullptr;

				auto* text = span ? rmlui_dynamic_cast< Rml::ElementText* >( span->GetFirstChild( ) ) : nullptr;
				if( text ) {
					document->Show( );
					context->Update( );
					context->Render( );  // the line's width is measured when it is drawn

					// the same width: the layout stays.
					text->SetText( "56.78" );
					kept  = !layout_probe_t::dirty( document );
					shown = text->GetLines( ).size( ) == 1 && text->GetLines( )[ 0 ].text == "56.78";

					// wider: laid out again.
					text->SetText( "123.45" );
					wider = layout_probe_t::dirty( document );
					context->Update( );
					context->Render( );
					laid_out = text->GetLines( ).size( ) == 1 && text->GetLines( )[ 0 ].text == "123.45";

					// so is text with a space in it.
					text->SetText( "12 3.4" );
					spaced = layout_probe_t::dirty( document );
				}

				if( document )
					document->Close( );

				Rml::RemoveContext( "text_layout" );
			}

			Rml::Shutdown( );

			if( !( kept && shown && wider && laid_out && spaced ) )
				std::printf( "\n  kept=%d shown=%d wider=%d laid_out=%d spaced=%d\n", kept, shown, wider, laid_out,
				             spaced );

			return kept && shown && wider && laid_out && spaced;
		}

		// the speed and timer panels drop their fixed width with the meter,
		// the pace and the splits it was meant for. the layout test
		// below can't tell: it reads every list as shown.
		bool test_hud_hidden_parts_free_space( ) {
			const auto holds = []( const char* file, const char* text ) {
				return read_text( fixture_path( file ) ).find( text ) != std::string::npos;
			};

			return holds( "../src/ui/screens/hud/speed.rml", "data-class-metered=\"view.meter\"" ) &&
			       holds( "../src/ui/screens/hud/speed.rml", "#hud-content.metered" ) &&
			       holds( "../src/ui/screens/hud/timer.rml", "data-class-lean=" ) &&
			       holds( "../src/ui/screens/hud/timer.rml", ".lean .width-floor" );
		}

		// a data-class expression of a HUD document, read the way the
		// "hud" model would: view.<option> from the option values, anything
		// else as shown (a number 1, a list of one, a non-empty text).
		struct hud_expression_t {
			const std::string&                           m_text;
			const std::map< std::string, std::int32_t >& m_view;
			std::size_t                                  m_at{ };

			void skip( ) {
				while( m_at < m_text.size( ) && m_text[ m_at ] == ' ' )
					++m_at;
			}

			bool take( const char* token ) {
				skip( );
				const std::size_t length = std::strlen( token );
				if( m_text.compare( m_at, length, token ) != 0 )
					return false;

				m_at += length;
				return true;
			}

			double primary( ) {
				skip( );

				if( take( "!" ) )
					return primary( ) == 0.0 ? 1.0 : 0.0;

				if( take( "(" ) ) {
					const double value = either( );
					take( ")" );

					return value;
				}

				if( take( "''" ) )
					return 0.0;

				const std::size_t start = m_at;
				while( m_at < m_text.size( ) && ( std::isalnum( static_cast< unsigned char >( m_text[ m_at ] ) ) ||
				                                  m_text[ m_at ] == '_' || m_text[ m_at ] == '.' ) )
					++m_at;

				const std::string word = m_text.substr( start, m_at - start );
				if( !word.empty( ) && std::isdigit( static_cast< unsigned char >( word[ 0 ] ) ) )
					return std::atof( word.c_str( ) );

				const auto found = word.rfind( "view.", 0 ) == 0 ? m_view.find( word.substr( 5 ) ) : m_view.end( );
				return found != m_view.end( ) ? found->second : 1.0;
			}

			double compared( ) {
				const double left = primary( );

				if( take( "==" ) )
					return left == primary( ) ? 1.0 : 0.0;

				if( take( "!=" ) )
					return left != primary( ) ? 1.0 : 0.0;

				return left;
			}

			double both( ) {
				double value = compared( );
				while( take( "&&" ) )
					value = ( compared( ) != 0.0 && value != 0.0 ) ? 1.0 : 0.0;

				return value;
			}

			double either( ) {
				double value = both( );
				while( take( "||" ) )
					value = ( both( ) != 0.0 || value != 0.0 ) ? 1.0 : 0.0;

				return value;
			}
		};

		// a HUD document as the test lays it out: stylesheets inline (no path to resolve), no data model, every
		// {{ value }} a short number and every list's template shown once, as plain elements.
		std::string hud_document_text( const std::string& path ) {
			std::string       text   = read_text( path );
			const std::string folder = std::filesystem::path{ path }.parent_path( ).u8string( ) + "/";

			for( std::size_t link = text.find( "<link " ); link != std::string::npos;
			     link             = text.find( "<link ", link ) ) {
				const std::size_t end  = text.find( "/>", link );
				const std::size_t href = text.find( "href=\"", link );

				const std::size_t close = href == std::string::npos ? std::string::npos : text.find( '"', href + 6 );
				if( end == std::string::npos || close == std::string::npos || close > end )
					return { };

				const std::string sheet = "<style>" + read_text( folder + text.substr( href + 6, close - href - 6 ) ) +
				                          "</style>";
				text.replace( link, end + 2 - link, sheet );
				link += sheet.size( );
			}

			for( std::size_t value = text.find( "{{" ); value != std::string::npos; value = text.find( "{{", value ) ) {
				const std::size_t end = text.find( "}}", value );
				if( end == std::string::npos )
					return { };

				text.replace( value, end + 2 - value, "00" );
			}

			// a list's template is only parsed when data-for is gone.
			for( const char* attribute : { " data-model=\"", " data-for=\"" } ) {
				for( std::size_t at = text.find( attribute ); at != std::string::npos;
				     at             = text.find( attribute, at ) ) {
					const std::size_t end = text.find( '"', at + std::strlen( attribute ) );
					if( end == std::string::npos )
						return { };

					text.erase( at, end + 1 - at );
				}
			}

			return text;
		}

		// a clock the test moves, so widths that tween reach their end before they are measured.
		struct moving_clock_t final : Rml::SystemInterface {
			double m_time{ };

			double GetElapsedTime( ) override {
				return m_time;
			}

			bool LogMessage( Rml::Log::Type, const Rml::String& ) override {
				return true;
			}
		};

		// a class an element binds, with its expression.
		struct bound_class_t {
			Rml::Element* m_element;
			std::string   m_name;
			std::string   m_expression;
		};

		// the bound classes under panel; returns how many values lack a width of their own.
		std::size_t collect_bound_classes( Rml::Element* panel, const std::string& id,
		                                   std::vector< bound_class_t >& bound ) {
			std::vector< Rml::Element* > stack{ panel };
			std::size_t                  failures{ };
			while( !stack.empty( ) ) {
				Rml::Element* at = stack.back( );
				stack.pop_back( );

				// its data-class attributes, "&amp;" read back.
				for( const auto& [ name, value ] : at->GetAttributes( ) ) {
					if( name.rfind( "data-class-", 0 ) == 0 ) {
						std::string expression = value.Get< Rml::String >( );
						for( std::size_t amp = expression.find( "&amp;" ); amp != std::string::npos;
						     amp             = expression.find( "&amp;" ) )
                            expression.replace( amp, 5, "&" );
						bound.push_back( { at, name.substr( 11 ), expression } );
					}
				}

				for( int child = 0; child < at->GetNumChildren( ); ++child )
					stack.push_back( at->GetChild( child ) );

				// a value is as wide as its text, from its width in the
				// model (.fit), on it or on its number.
				if( at->IsClassSet( "readout-value" ) ) {
					bool fits = false;
					for( int child = -1; !fits && child < at->GetNumChildren( ); ++child ) {
						Rml::Element* number = child < 0 ? at : at->GetChild( child );
						fits = number->IsClassSet( "fit" ) && number->HasAttribute( "data-style-width" );
					}

					if( !fits ) {
						std::printf( "\n  %s: %s has no width of its own", id.c_str( ), at->GetAddress( ).c_str( ) );
						++failures;
					}
				}
			}

			return failures;
		}

		using option_view_t = std::map< std::string, std::int32_t >;

		// the option values to try: the defaults, every toggle on and off at once, each alone
		// on and each alone off, and each choice's every pick over the defaults.
		std::vector< option_view_t > option_views( const hud::option_table_t& table ) {
			option_view_t                defaults;
			std::vector< std::size_t >   toggles;
			std::vector< option_view_t > views;

			for( std::size_t option = hud::common_option_count; option < table.count( ); ++option ) {
				const hud::option_t* entry = table.at( option );
				defaults[ entry->m_id ]    = entry->m_default;

				if( entry->m_type == hud::option_type_t::toggle )
					toggles.push_back( option );
			}

			// the toggles, together and one by one.
			std::vector< option_view_t > toggled{ defaults };

			for( const std::int32_t all : { 0, 1 } ) {
				auto view = defaults;

				for( const std::size_t option : toggles )
					view[ table.at( option )->m_id ] = all;

				toggled.push_back( view );

				for( const std::size_t option : toggles ) {
					auto single                        = view;
					single[ table.at( option )->m_id ] = 1 - all;
					toggled.push_back( single );
				}
			}

			// and every pick of each choice over each of those.
			for( const auto& view : toggled ) {
				views.push_back( view );

				for( std::size_t option = hud::common_option_count; option < table.count( ); ++option ) {
					const hud::option_t* entry = table.at( option );
					for( std::int32_t pick = 0; entry->m_type == hud::option_type_t::choice &&
					                            pick < static_cast< std::int32_t >( entry->m_choice_count );
					     ++pick ) {
						auto chosen           = view;
						chosen[ entry->m_id ] = pick;
						views.push_back( chosen );
					}
				}
			}

			return views;
		}

		// whether the panel's room is just what shows in it, and what keeps room showing nothing.
		struct room_t {
			std::string m_empty;
			bool        m_fits{ };
			float       m_left{ };
			float       m_top{ };
			float       m_right{ };
			float       m_bottom{ };
		};

		room_t measure_room( Rml::Element* panel ) {
			// what shows: an element with text of its own or with no
			// element showing inside it. one whose every part is hidden
			// shows nothing and must take no room.
			float                        left = 1e9f, top = 1e9f, right = -1e9f, bottom = -1e9f;
			std::string                  empty;
			std::vector< Rml::Element* > walk;

			for( int child = 0; child < panel->GetNumChildren( ); ++child )
				walk.push_back( panel->GetChild( child ) );
			while( !walk.empty( ) ) {
				Rml::Element* at = walk.back( );
				walk.pop_back( );

				if( at->GetTagName( ) == "#text" || !at->IsVisible( ) )
					continue;

				bool text_of_its_own = false, parts = false, parts_shown = false;

				for( int child = 0; child < at->GetNumChildren( ); ++child ) {
					Rml::Element* part = at->GetChild( child );
					if( auto* words = rmlui_dynamic_cast< Rml::ElementText* >( part ) )
						text_of_its_own = text_of_its_own ||
						                  words->GetText( ).find_first_not_of( " \t\r\n" ) != Rml::String::npos;
					else {
						parts       = true;
						parts_shown = parts_shown || part->IsVisible( );
						walk.push_back( part );
					}
				}

				const Rml::Vector2f size   = at->GetBox( ).GetSize( Rml::BoxArea::Border );
				const Rml::Vector2f offset = at->GetAbsoluteOffset( Rml::BoxArea::Border );

				if( size.x <= 0.5f || size.y <= 0.5f || ( parts_shown && !text_of_its_own ) )
					continue;

				if( parts && !text_of_its_own ) {
					empty = at->GetAddress( );
					continue;
				}

				left   = std::min< float >( left, offset.x );
				top    = std::min< float >( top, offset.y );
				right  = std::max< float >( right, offset.x + size.x );
				bottom = std::max< float >( bottom, offset.y + size.y );
			}

			const Rml::Vector2f inside = panel->GetAbsoluteOffset( Rml::BoxArea::Content );
			const Rml::Vector2f room   = panel->GetBox( ).GetSize( Rml::BoxArea::Content );
			const bool          shown  = right > left;

			// the spare room on each side.
			const bool fits = !shown || ( left - inside.x <= 1.5f && top - inside.y <= 1.5f &&
			                              inside.x + room.x - right <= 1.5f && inside.y + room.y - bottom <= 1.5f );
			return {
			    empty, fits, left - inside.x, top - inside.y, inside.x + room.x - right, inside.y + room.y - bottom };
		}

		void report_room( const std::string& id, const option_view_t& view, const room_t& room ) {
			std::string options;

			for( const auto& [ option, value ] : view )
				options += " " + option + "=" + std::to_string( value );

			if( !room.m_empty.empty( ) )
				std::printf( "\n  %s:%s: %s shows nothing but keeps its room", id.c_str( ), options.c_str( ),
				             room.m_empty.c_str( ) );
			else
				std::printf( "\n  %s:%s: room left around what shows (%.0f %.0f %.0f %.0f)", id.c_str( ),
				             options.c_str( ), room.m_left, room.m_top, room.m_right, room.m_bottom );
		}

		bool load_fonts( std::initializer_list< const char* > names ) {
			bool loaded = true;

			for( const char* font : names )
				loaded = loaded && Rml::LoadFontFace( fixture_path(
				                       ( std::string{ "../src/ui/theme/fonts/" } + font + ".ttf" ).c_str( ) ) );

			return loaded;
		}

		// one element's document through every option mix; returns what didn't fit.
		std::size_t element_keeps_room( Rml::Context& context, moving_clock_t& log, const hud::HudRegistry& registry,
		                                std::size_t index, std::size_t& checked ) {
			std::size_t failures{ };

			const hud::hud_element_t* element = registry.element( index );
			const std::string         text =
			    hud_document_text( fixture_path( ( "../src/ui/" + element->m_document ).c_str( ) ) );
			Rml::ElementDocument* document = text.empty( ) ? nullptr : context.LoadDocumentFromMemory( text );

			// the element's content, or its root.
			Rml::Element* panel = document ? document->GetElementById( "hud-content" ) : nullptr;
			if( document && !panel )
				panel = document->GetFirstChild( );

			if( !panel ) {
				std::printf( "\n  %s: not laid out", element->m_id.c_str( ) );
				++failures;

				if( document )
					document->Close( );

				return failures;
			}

			document->Show( );

			// every element's bound classes, and its values' widths.
			std::vector< bound_class_t > bound;
			failures += collect_bound_classes( panel, element->m_id, bound );

			const hud::option_table_t table = registry.options( index );
			const auto                views = option_views( table );

			for( const auto& view : views ) {
				// set the classes these options give, and let widths settle.
				for( const bound_class_t& entry : bound ) {
					hud_expression_t expression{ entry.m_expression, view };
					entry.m_element->SetClass( entry.m_name, expression.either( ) != 0.0 );
				}

				for( int frame = 0; frame < 6; ++frame ) {
					context.Update( );
					log.m_time += 0.05;
				}

				++checked;

				const room_t room = measure_room( panel );
				if( room.m_empty.empty( ) && room.m_fits )
					continue;

				++failures;
				report_room( element->m_id, view, room );
			}

			document->Close( );

			return failures;
		}

		// every built-in HUD element, in every layout and option mix: no part that shows nothing keeps a box, and
		// what shows reaches every edge of the panel, each value as wide as its text (hud_element.rcss, .fit).
		bool test_hud_every_part_gives_space_back( ) {
			Events             events;
			Config             config;
			Ui                 ui;
			hud::Hud           hud;
			hud::hud_sources_t sources{ };
			sources.m_ui     = &ui;
			sources.m_config = &config;
			sources.m_events = &events;

			if( !hud.install( sources ) )
				return false;

			moving_clock_t log;
			list_render_t  render;
			Rml::SetSystemInterface( &log );
			Rml::SetRenderInterface( &render );

			if( !Rml::Initialise( ) ) {
				hud.remove( );
				return false;
			}

			const bool  fonts = load_fonts( { "Inter-Regular", "Inter-Medium", "Inter-SemiBold", "Inter-Bold",
			                                  "JetBrainsMono-Medium", "JetBrainsMono-SemiBold" } );
			std::size_t checked{ }, failures{ };

			Rml::Context*           context  = fonts ? Rml::CreateContext( "hud_every_part", { 1280, 720 } ) : nullptr;
			const hud::HudRegistry& registry = hud.registry( );
			for( std::size_t index = 0; context && index < registry.count( ); ++index ) {
				failures += element_keeps_room( *context, log, registry, index, checked );
			}

			Rml::RemoveContext( "hud_every_part" );
			Rml::Shutdown( );
			hud.remove( );

			if( failures )
				std::printf( "\n" );

			return context && checked > 0 && failures == 0;
		}

		// the track's markup with its row once per option; empty when the row isn't there.
		std::string options_markup( std::string markup, std::size_t rows ) {
			const std::size_t slot = markup.find( "<div data-for=\"option : options\">" );
			if( slot == std::string::npos ) {
				return { };
			}

			// one slot, without bindings or placeholders.
			markup.replace( slot, std::strlen( "<div data-for=\"option : options\">" ), "<div class=\"option-slot\">" );

			for( std::size_t at = markup.find( " data-" ); at != std::string::npos; at = markup.find( " data-", at ) ) {
				const std::size_t quote = markup.find( '"', markup.find( '=', at ) + 2 );
				markup.erase( at, quote + 1 - at );
			}

			for( std::size_t at = markup.find( "{{" ); at != std::string::npos; at = markup.find( "{{", at ) )
				markup.erase( at, markup.find( "}}", at ) + 2 - at );

			// the row once per option, as the list would make it.
			const std::size_t row_at   = markup.find( "<div class=\"option-slot\">" );
			std::size_t       slot_end = row_at + 1;
			for( int depth = 1; depth > 0 && slot_end != std::string::npos; ) {
				const std::size_t open  = markup.find( "<div", slot_end );
				const std::size_t close = markup.find( "</div>", slot_end );
				const bool        empty = open < close && markup[ markup.find( '>', open ) - 1 ] == '/';  // <div .../>
				if( open >= close )
					--depth;

				else if( !empty )
					++depth;

				slot_end = ( open < close ? open : close ) + 1;
			}

			slot_end += std::strlen( "</div>" ) - 1;
			const std::string template_row = markup.substr( row_at, slot_end - row_at );

			for( std::size_t index = 1; index < rows; ++index )
				markup.insert( slot_end, template_row );

			return markup;
		}

		void fill_option_rows( const std::vector< Rml::Element* >& slots, const hud::option_table_t& table ) {
			// each row as the editor fills it: its heading, label and only
			// its own control, with its choices.
			for( std::size_t index = 0; index < table.count( ); ++index ) {
				const hud::option_t& option = *table.at( index );
				Rml::ElementList     parts;
				slots[ index ]->GetElementsByClassName( parts, "panel-option-heading" );

				const char* heading = hud::option_heading( table, index );
				if( heading[ 0 ] )
					parts[ 0 ]->SetInnerRML( heading );
				else
					parts[ 0 ]->GetParentNode( )->RemoveChild( parts[ 0 ] );

				parts.clear( );
				slots[ index ]->GetElementsByClassName( parts, "panel-option-label" );
				parts[ 0 ]->SetInnerRML( option.m_label );

				Rml::Element* const row = parts[ 0 ]->GetParentNode( );
				for( int child = row->GetNumChildren( ) - 1; child > 0; --child ) {
					Rml::Element* control = row->GetChild( child );
					const bool toggle = control->IsClassSet( "toggle" ) && option.m_type == hud::option_type_t::toggle;
					const bool choice = control->IsClassSet( "segmented" ) &&
					                    option.m_type == hud::option_type_t::choice;

					const bool number = control->IsClassSet( "panel-option-number" ) &&
					                    option.m_type == hud::option_type_t::number;
					if( !toggle && !choice && !number ) {
						row->RemoveChild( control );
						continue;
					}

					for( int segment = control->GetNumChildren( ) - 1; choice && segment >= 0; --segment ) {
						if( static_cast< std::size_t >( segment ) >= option.m_choice_count )
							control->RemoveChild( control->GetChild( segment ) );
						else
							control->GetChild( segment )->SetInnerRML( option.m_choices[ segment ].m_label );
					}
				}
			}
		}

		void settle( moving_clock_t& clock, Rml::Context& context, int updates ) {
			for( int update = 0; update < updates; ++update ) {
				clock.m_time += 0.05;
				context.Update( );
			}
		}

		Rml::Element* options_panel( Rml::ElementDocument* document ) {
			Rml::ElementList panels;
			document->GetElementsByClassName( panels, "options" );

			return panels[ 0 ];
		}

		std::size_t options_panel_off_screen( Rml::ElementDocument* document, Rml::Element* scroll,
		                                      const int ( &screen )[ 2 ] ) {
			// on screen, clear of the bar's strip, and scrolling inside.
			Rml::Element* const panel  = options_panel( document );
			const float         height = static_cast< float >( screen[ 1 ] );
			const Rml::Vector2f at     = panel->GetAbsoluteOffset( Rml::BoxArea::Border );
			const Rml::Vector2f size   = panel->GetBox( ).GetSize( Rml::BoxArea::Border );
			const float         strip  = hud::editor_bar_strip( static_cast< float >( screen[ 0 ] ), height );
			const bool          capped = at.y >= strip && at.y + size.y <= height - strip && size.y > 0.0f;

			const bool overflows = scroll->GetScrollHeight( ) > scroll->GetClientHeight( ) + 1.0f;
			if( !capped || !overflows ) {
				std::printf( "\n  %dx%d: panel %.0f to %.0f of %.0f, scrolls %d", screen[ 0 ], screen[ 1 ], at.y,
				             at.y + size.y, height, overflows );
				return 1;
			}

			return 0;
		}

		std::size_t option_labels_cut( Rml::Element* panel, const std::vector< Rml::Element* >& slots,
		                               const hud::option_table_t& table, const int ( &screen )[ 2 ] ) {
			std::size_t failures{ };

			// every label whole, beside its control or over it, and the
			// control inside the panel's content.
			const float right = panel->GetAbsoluteOffset( Rml::BoxArea::Content ).x +
			                    panel->GetBox( ).GetSize( Rml::BoxArea::Content ).x;

			for( std::size_t index = 0; index < table.count( ); ++index ) {
				Rml::ElementList rows;
				slots[ index ]->GetElementsByClassName( rows, "panel-option" );
				Rml::Element* const label   = rows[ 0 ]->GetChild( 0 );
				Rml::Element* const control = rows[ 0 ]->GetChild( 1 );
				const float         label_x = label->GetAbsoluteOffset( Rml::BoxArea::Border ).x +
				                      label->GetBox( ).GetSize( Rml::BoxArea::Border ).x;
				const float label_y = label->GetAbsoluteOffset( Rml::BoxArea::Border ).y +
				                      label->GetBox( ).GetSize( Rml::BoxArea::Border ).y;
				const Rml::Vector2f place = control->GetAbsoluteOffset( Rml::BoxArea::Border );
				const float         end   = place.x + control->GetBox( ).GetSize( Rml::BoxArea::Border ).x;

				const bool apart = label_x <= place.x + 0.5f || label_y <= place.y + 0.5f;
				if( !apart || end > right + 0.5f ) {
					std::printf( "\n  %dx%d: %s: label to %.0f, control %.0f to %.0f, panel to %.0f", screen[ 0 ],
					             screen[ 1 ], table.at( index )->m_label, label_x, place.x, end, right );
					++failures;
				}
			}

			return failures;
		}

		std::size_t option_focus_not_followed( moving_clock_t& clock, Rml::Context& context, Rml::Element* scroll,
		                                       const std::vector< Rml::Element* >& slots, const int ( &screen )[ 2 ] ) {
			// the last option focused scrolls into view whole; a new
			// selection (the serial) back to the top.
			slots.back( )->GetChild( 0 )->SetAttribute( "on", "" );
			settle( clock, context, 40 );
			const float view_top    = scroll->GetAbsoluteOffset( Rml::BoxArea::Padding ).y;
			const float view_bottom = view_top + scroll->GetClientHeight( );
			const float row_top     = slots.back( )->GetAbsoluteOffset( Rml::BoxArea::Border ).y;
			const float row_bottom  = row_top + slots.back( )->GetBox( ).GetSize( Rml::BoxArea::Border ).y;
			const float scrolled    = scroll->GetScrollTop( );
			const bool  in_view     = scrolled > 0.0f && row_top >= view_top - 0.5f && row_bottom <= view_bottom + 0.5f;

			// a new selection goes back to the top.
			scroll->GetChild( 0 )->GetChild( 0 )->SetAttribute( "on", "1" );
			settle( clock, context, 40 );

			const bool top = scroll->GetScrollTop( ) < 0.5f;
			if( !in_view || !top ) {
				std::printf( "\n  %dx%d: last option %.0f to %.0f in %.0f to %.0f (scrolled %.0f), back to top %d",
				             screen[ 0 ], screen[ 1 ], row_top, row_bottom, view_top, view_bottom, scrolled, top );
				return 1;
			}

			return 0;
		}

		// a built-in element's option table; empty when there is no such element.
		hud::option_table_t options_of( const hud::HudRegistry& registry, const char* id ) {
			for( std::size_t index = 0; index < registry.count( ); ++index ) {
				if( registry.element( index )->m_id == id )
					return registry.options( index );
			}

			return { };
		}

		// the editor's panel with a row per option of the table; empty when its markup isn't there.
		std::string options_page( const hud::option_table_t& table ) {
			// the panel's markup, its row once (the list's template) and no bindings.
			const std::string page     = read_text( fixture_path( "../src/ui/screens/hud_editor/hud_editor.rml" ) );
			const std::size_t style    = page.find( "<style>" );
			const std::size_t style_to = page.find( "</style>" );
			const std::size_t track    = page.find( "<div class=\"options-track\">" );
			const std::size_t track_to = page.find( "<div class=\"share-track\">" );

			if( style == std::string::npos || style_to == std::string::npos || track == std::string::npos ||
			    track_to == std::string::npos || table.count( ) <= hud::common_option_count ) {
				return { };
			}

			const std::string markup = options_markup( page.substr( track, track_to - track ), table.count( ) );
			if( markup.empty( ) ) {
				return { };
			}

			// with the theme's styles and the screen's own.
			return "<rml><head><style>" + read_text( fixture_path( "../src/ui/theme/theme.rcss" ) ) +
			       read_text( fixture_path( "../src/ui/theme/components.rcss" ) ) +
			       page.substr( style + 7, style_to - style - 7 ) + "</style></head><body>" + markup + "</body></rml>";
		}

		// one screen size of the test below; returns what didn't fit.
		std::size_t options_panel_fails( moving_clock_t& clock, bool fonts, const std::string& text,
		                                 const hud::option_table_t& table, const int ( &screen )[ 2 ] ) {
			// load the panel at this size.
			Rml::Context* context = fonts ? Rml::CreateContext( "hud_options_panel", { screen[ 0 ], screen[ 1 ] } )
			                              : nullptr;
			Rml::ElementDocument* document = context ? context->LoadDocumentFromMemory( text ) : nullptr;
			Rml::ElementList      found;

			if( document )
				document->GetElementsByClassName( found, "option-slot" );

			Rml::ElementList scrolls;

			if( document )
				document->GetElementsByClassName( scrolls, "options-scroll" );

			if( found.size( ) != table.count( ) || scrolls.size( ) != 1 ) {
				std::printf( "\n  %dx%d: no options panel (%d rows, %d lists)", screen[ 0 ], screen[ 1 ],
				             static_cast< int >( found.size( ) ), static_cast< int >( scrolls.size( ) ) );
				if( context )
					Rml::RemoveContext( "hud_options_panel" );

				return 1;
			}

			context->SetDensityIndependentPixelRatio( ui_dp_ratio( static_cast< float >( screen[ 1 ] ) ) );
			document->Show( );
			Rml::Element* const scroll = scrolls[ 0 ];

			fill_option_rows( { found.begin( ), found.end( ) }, table );
			const std::vector< Rml::Element* > slots( found.begin( ), found.end( ) );

			settle( clock, *context, 20 );

			std::size_t failures = options_panel_off_screen( document, scroll, screen );

			failures += option_labels_cut( options_panel( document ), slots, table, screen );

			failures += option_focus_not_followed( clock, *context, scroll, slots, screen );

			document->Close( );
			Rml::RemoveContext( "hud_options_panel" );

			return failures;
		}

		// the editor's options panel with the longest table (Performance), at 720p and 1080p: it stays on screen and
		// scrolls inside, every label and control shows whole, and a focused option scrolls into view, a new
		// selection back to the top.
		bool test_hud_options_panel_fits( ) {
			Events             events;
			Config             config;
			Ui                 ui;
			hud::Hud           hud;
			hud::hud_sources_t sources{ };
			sources.m_ui     = &ui;
			sources.m_config = &config;
			sources.m_events = &events;

			if( !hud.install( sources ) )
				return false;

			// the Performance element's options, the longest table.
			const hud::option_table_t table = options_of( hud.registry( ), "performance" );
			const std::string         text  = options_page( table );
			if( text.empty( ) ) {
				hud.remove( );
				return false;
			}

			moving_clock_t clock;
			list_render_t  render;
			Rml::SetSystemInterface( &clock );
			Rml::SetRenderInterface( &render );

			if( !Rml::Initialise( ) ) {
				hud.remove( );
				return false;
			}

			register_keep_in_view_element( );

			const bool fonts = load_fonts( { "Inter-Regular", "Inter-Medium", "Inter-SemiBold", "JetBrainsMono-Medium",
			                                 "JetBrainsMono-SemiBold" } );

			std::size_t failures = fonts ? 0 : 1;
			const int   screens[][ 2 ]{ { 1280, 720 }, { 1920, 1080 } };

			for( const auto& screen : screens ) {
				// load the panel at this size.
				failures += options_panel_fails( clock, fonts, text, table, screen );
			}

			Rml::Shutdown( );
			hud.remove( );

			if( failures )
				std::printf( "\n" );

			return failures == 0;
		}

		bool test_hud_speed( ) {
			std::int32_t total{ }, horizontal{ }, vertical{ }, fill{ };
			hud::speed_values( { 300.0f, 40.0f, 96.0f }, total, horizontal, vertical, fill );
			const bool moving = total == 318 && horizontal == 303 && vertical == 96 && fill == 64;
			hud::speed_values( { 0.0f, 0.0f, -900.0f }, total, horizontal, vertical, fill );

			return moving && total == 900 && horizontal == 0 && vertical == -900 && fill == 100;
		}

		// elements get a placement per layout; any RML document can be one.
		bool test_hud_registry( ) {
			Ui               ui;
			hud::HudRegistry registry;
			registry.install( ui, nullptr );

			const bool added = registry.add( { "speed", "screens/hud/speed.rml", "Speed", 0.4f, 0.8f, true } ) &&
			                   registry.add( { "mod_chip", "C:/mods/x/chip.rml", "Chip", 0.1f, 0.1f, false } ) &&
			                   !registry.add( { "speed", "other.rml", "Again", 0.0f, 0.0f, true } ) &&
			                   !registry.add( { "Bad Id", "x.rml", "Bad", 0.0f, 0.0f, true } );

			const bool placed = registry.visible( 0 ) && std::fabs( registry.layout( 0 ).m_x - 0.4f ) < 1e-6f &&
			                    !registry.placement( 1, hud::layout_id_t::practice ).m_visible;

			// a placement set shows at once.
			const bool changed = registry.set_placement( 0, hud::layout_id_t::challenge_mode,
			                                             { { hud::anchor_t::top_left, 0.5f, 0.8f }, false } ) &&
			                     !registry.visible( 0 ) && std::fabs( registry.layout( 0 ).m_x - 0.5f ) < 1e-6f;
			const bool removed = registry.remove_element( "mod_chip" ) && !registry.remove_element( "mod_chip" ) &&
			                     registry.count( ) == 1;
			registry.remove( );

			return added && placed && changed && removed;
		}

		// a store with a PB of 9.41 split at Entry 1.96 and Button 5.01, a
		// timer running against it, the session stats counting its attempts
		// (installed first, as in the client), and the HUD watching them.
		struct hud_rig_t {
			TempFolder             m_folder{ "hud" };
			Events                 m_events;
			Store                  m_store;
			Config                 m_config;
			Ui                     m_ui;
			attempts::SessionStats m_attempts;
			timer::Timer           m_timer;
			hud::Hud               m_hud;
			game_state_t           m_state{ };
			std::uint64_t          m_frame{ };
			std::int32_t           m_world_record{ no_time };

			~hud_rig_t( ) {
				m_hud.remove( );
				m_timer.remove( );
				m_attempts.remove( );
				m_store.close( );
			}

			static bool board_run( void* context, const char*, timer::comparison_t comparison,
			                       timer::board_run_t& run ) {
				run.m_ticks = static_cast< hud_rig_t* >( context )->m_world_record;
				return comparison != timer::comparison_t::personal_best;
			}

			// a store holding one 9.41 PB, then the HUD over it.
			bool start( ) {
				const std::string folder = m_folder.path( );
				if( !m_store.open( folder.c_str( ) ) )
					return false;

				attempt_t pb{ };
				std::snprintf( pb.m_map, sizeof( pb.m_map ), "sp_a1_intro2" );
				std::snprintf( pb.m_category, sizeof( pb.m_category ), "cm" );
				pb.m_result = attempt_result_t::finished;
				pb.m_ticks  = 565;
				const split_t splits[]{ { "Entry", 118 }, { "Button", 301 }, { "Exit", 565 } };
				m_store.record_attempt( pb, splits, 3 );
				m_store.close( );

				if( !m_store.open( folder.c_str( ) ) )
					return false;

				hud::hud_sources_t sources{ };
				sources.m_ui       = &m_ui;
				sources.m_config   = &m_config;
				sources.m_events   = &m_events;
				sources.m_store    = &m_store;
				sources.m_timer    = &m_timer;
				sources.m_attempts = &m_attempts;

				// the boards' WR is m_world_record, without splits.
				timer::timer_sources_t timer_sources{ &m_events, &m_store, nullptr };
				timer_sources.m_config    = &m_config;
				timer_sources.m_board_run = board_run;
				timer_sources.m_context   = this;

				if( !m_attempts.install( { &m_events, &m_timer } ) || !m_timer.install( timer_sources ) ||
				    !m_hud.install( sources ) )
					return false;

				m_state.m_interval_per_tick = 1.0f / 60.0f;
				m_state.m_challenge_mode    = true;
				m_state.m_player.m_known    = true;

				return true;
			}

			void frame( ) {
				m_events.dispatch( frame_event_t{ ++m_frame, 0.016f, &m_state } );
			}
		};

		// speed and inputs are off by default; this switches them on in every layout.
		void show_speed_and_inputs( hud::HudRegistry& registry ) {
			for( std::size_t index = 0; index < registry.count( ); ++index ) {
				if( registry.element( index )->m_id != "speed" && registry.element( index )->m_id != "inputs" )
					continue;

				for( std::size_t layout = 0; layout < hud::layout_count; ++layout ) {
					hud::placement_t placement = registry.placement( index, static_cast< hud::layout_id_t >( layout ) );
					placement.m_visible        = true;
					registry.set_placement( index, static_cast< hud::layout_id_t >( layout ), placement );
				}
			}
		}

		// splits against the PB: Entry and Button reached ahead, Exit next.
		bool hud_splits_against_pb( hud_rig_t& rig ) {
			rig.m_timer.split( "Entry", 1115 );
			rig.m_timer.split( "Button", 1292 );
			rig.m_state.m_tick = 1438;
			rig.frame( );
			const hud::split_row_t* rows = rig.m_hud.splits( );

			return rig.m_hud.split_count( ) == 3 && std::strcmp( rows[ 0 ].m_name, "Entry" ) == 0 &&
			       std::strcmp( rows[ 0 ].m_time, "1.91" ) == 0 && std::strcmp( rows[ 0 ].m_delta, "-0.05" ) == 0 &&
			       rows[ 0 ].m_ahead && std::strcmp( rows[ 1 ].m_delta, "-0.15" ) == 0 && rows[ 2 ].m_current &&
			       rows[ 2 ].m_target && std::strcmp( rows[ 2 ].m_time, "9.41" ) == 0 &&
			       rows[ 2 ].m_delta[ 0 ] == '\0' && std::strcmp( rig.m_hud.time_text( ), "7.30" ) == 0 &&
			       std::strcmp( rig.m_hud.delta_text( ), "-0.15" ) == 0;
		}

		bool test_hud_updates( ) {
			hud_rig_t rig;

			if( !rig.start( ) || rig.m_hud.registry( ).count( ) != hud::Hud::element_count )
				return false;

			show_speed_and_inputs( rig.m_hud.registry( ) );

			// the menu: hidden, nothing pushed.
			rig.frame( );
			const bool menu = !rig.m_hud.visible( ) && !rig.m_ui.hud_visible( );

			// a chamber loads: still hidden while loading, then shown.
			std::snprintf( rig.m_state.m_map, sizeof( rig.m_state.m_map ), "sp_a1_intro2" );
			rig.m_state.m_loading = true;
			rig.frame( );
			const bool loading    = !rig.m_hud.visible( );
			rig.m_state.m_loading = false;
			rig.m_events.dispatch( map_loaded_event_t{ "sp_a1_intro2" } );
			rig.m_events.dispatch( level_start_event_t{ "sp_a1_intro2", 1000 } );
			rig.m_events.dispatch( cm_timer_start_event_t{ 1000 } );
			rig.m_state.m_tick              = 1000;
			rig.m_state.m_player.m_velocity = { 300.0f, 40.0f, 96.0f };
			rig.frame( );
			const bool shown = rig.m_hud.visible( ) && rig.m_ui.hud_visible( ) && rig.m_hud.speed( ) == 318;

			// the same frame again pushes nothing.
			const std::uint64_t before = rig.m_hud.pushes( );
			rig.frame( );
			const bool idle = rig.m_hud.pushes( ) == before;

			// one key down: exactly that key; one tick later: exactly the time.
			rig.m_state.m_player.m_buttons = button_jump;
			rig.frame( );
			const bool key     = rig.m_hud.pushes( ) == before + 1;
			rig.m_state.m_tick = 1001;
			rig.frame( );
			const bool tick = rig.m_hud.pushes( ) == before + 2;

			const bool splits = hud_splits_against_pb( rig );

			// the status chip shows the run badge it is handed.
			rig.m_hud.set_badge( "Practice", run_mode::badge_level_t::practice );
			rig.frame( );
			const bool practice = std::strcmp( rig.m_hud.status_text( ), "Practice" ) == 0;

			// back to the menu hides it again.
			rig.m_state.m_map[ 0 ] = '\0';
			rig.frame( );

			const bool hidden = !rig.m_hud.visible( );
			if( !( menu && loading && shown && idle && key && tick && splits && practice && hidden ) )
				std::printf(
				    "  menu=%d loading=%d shown=%d idle=%d key=%d tick=%d splits=%d practice=%d hidden=%d time=%s\n",
				    menu, loading, shown, idle, key, tick, splits, practice, hidden, rig.m_hud.time_text( ) );

			return menu && loading && shown && idle && key && tick && splits && practice && hidden;
		}

		// the splits panel against each comparison: its label, the
		// deltas, the splits ahead, gold colouring and the finished line.
		// an attempt up to Button against the best segments, which a reset made faster at Entry.
		bool hud_start_against_best_segments( hud_rig_t& rig ) {
			// a reset with a faster Entry: its gold is 100, Button's stays 183.
			attempt_t reset{ };
			std::snprintf( reset.m_map, sizeof( reset.m_map ), "sp_a1_intro2" );
			std::snprintf( reset.m_category, sizeof( reset.m_category ), "cm" );
			reset.m_result = attempt_result_t::reset;
			reset.m_ticks  = 200;
			const split_t entry[]{ { "Entry", 100 } };
			rig.m_store.record_attempt( reset, entry, 1 );
			const std::string folder = rig.m_folder.path( );
			rig.m_store.close( );

			if( !rig.m_store.open( folder.c_str( ) ) )
				return false;

			std::snprintf( rig.m_state.m_map, sizeof( rig.m_state.m_map ), "sp_a1_intro2" );
			rig.m_events.dispatch( map_loaded_event_t{ "sp_a1_intro2" } );
			rig.m_events.dispatch( level_start_event_t{ "sp_a1_intro2", 1000 } );
			rig.m_timer.set_comparison( timer::comparison_t::best_segments );
			rig.m_events.dispatch( cm_timer_start_event_t{ 1000 } );
			rig.m_timer.split( "Entry", 1115 );
			rig.m_timer.split( "Button", 1292 );
			rig.m_state.m_tick = 1438;
			rig.frame( );

			return true;
		}

		bool test_hud_comparison( ) {
			hud_rig_t rig;
			rig.m_world_record = 540;  // 9.00

			if( !rig.start( ) || !hud_start_against_best_segments( rig ) )
				return false;

			// best segments: Entry 1.66, Button 1.66 + 3.05 = 4.71, Exit 9.11.
			// Button's segment (2.95) beats its gold, Entry's doesn't.
			const hud::split_row_t* rows = rig.m_hud.splits( );
			const bool              best = std::strcmp( rig.m_hud.comparison_text( ), "vs Best segments 9.11" ) == 0 &&
			                  rig.m_hud.split_count( ) == 3 && std::strcmp( rows[ 0 ].m_delta, "+0.25" ) == 0 &&
			                  rows[ 0 ].m_behind && !rows[ 0 ].m_gold &&
			                  std::strcmp( rows[ 1 ].m_delta, "+0.15" ) == 0 && rows[ 1 ].m_gold &&
			                  std::strcmp( rows[ 2 ].m_time, "9.11" ) == 0 && rows[ 2 ].m_delta[ 0 ] == '\0' &&
			                  std::strcmp( rig.m_hud.delta_text( ), "+0.15" ) == 0;

			// nothing changed: nothing pushed but the time.
			const std::uint64_t before = rig.m_hud.pushes( );
			rig.frame( );
			const bool idle = rig.m_hud.pushes( ) == before;

			// switched to the WR mid-attempt: no split times, so a dash.
			rig.m_timer.set_comparison( timer::comparison_t::world_record );
			rig.frame( );
			const bool world = std::strcmp( rig.m_hud.comparison_text( ), "vs WR 9.00" ) == 0 &&
			                   std::strcmp( rows[ 0 ].m_delta, "\xE2\x80\x94" ) == 0 && !rows[ 0 ].m_ahead &&
			                   !rows[ 0 ].m_behind && rows[ 1 ].m_gold && !rows[ 2 ].m_target &&
			                   std::strcmp( rows[ 2 ].m_time, "\xE2\x80\x94" ) == 0 && rows[ 2 ].m_delta[ 0 ] == '\0' &&
			                   rig.m_hud.delta_text( )[ 0 ] == '\0';

			// the finish compares against the WR's time: 9.33 against 9.00.
			rig.m_events.dispatch( cm_timer_stop_event_t{ 1560, 560, true } );
			rig.frame( );
			const bool finished = std::strcmp( rig.m_hud.delta_text( ), "+0.33" ) == 0 &&
			                      std::strcmp( rig.m_hud.time_text( ), "9.33" ) == 0;

			// and against the PB's (9.41) once switched back.
			rig.m_timer.set_comparison( timer::comparison_t::personal_best );
			rig.frame( );

			const bool personal = std::strcmp( rig.m_hud.comparison_text( ), "vs PB 9.41" ) == 0 &&
			                      std::strcmp( rig.m_hud.delta_text( ), "-0.08" ) == 0 &&
			                      std::strcmp( rows[ 0 ].m_delta, "-0.05" ) == 0 && rows[ 0 ].m_ahead;
			if( !( best && idle && world && finished && personal ) )
				std::printf( "  best=%d idle=%d world=%d finished=%d personal=%d label=%s delta=%s rows=%s %s %s\n",
				             best, idle, world, finished, personal, rig.m_hud.comparison_text( ),
				             rig.m_hud.delta_text( ), rows[ 0 ].m_delta, rows[ 1 ].m_delta, rows[ 2 ].m_delta );

			return best && idle && world && finished && personal;
		}

		// the editor's options for the two parts, and layouts saved before.
		bool hud_gold_options( hud_rig_t& rig ) {
			// each part has its own option in the editor, on by default.
			const hud::option_table_t   table   = rig.m_hud.registry( ).options( 0 );
			const hud::option_values_t* view    = rig.m_hud.view( "timer" );
			bool                        options = view != nullptr;

			for( const char* id : { "sum_of_best", "gold_flash" } )
				options = options && table.find( id ) < table.count( ) && ( *view )[ table.find( id ) ] == 1;

			// the time save went with its column. layouts save options
			// by id, so one saved with it on, or off, loads with its word
			// skipped and every other option where it was.
			const hud::option_values_t old =
			    hud::parse_options( table, " splits=5 decimals=1 time_save=0 sum_of_best=0 gold_flash=0" );
			const bool old_layout = table.find( "time_save" ) == table.count( ) && old[ table.find( "splits" ) ] == 5 &&
			                        old[ table.find( "decimals" ) ] == 0 && old[ table.find( "sum_of_best" ) ] == 0 &&
			                        old[ table.find( "gold_flash" ) ] == 0 && old[ table.find( "pace" ) ] == 1 &&
			                        hud::parse_options( table, " time_save=1" ) == hud::default_values( table );

			return options && old_layout;
		}

		bool hud_gold_stays_unlit( hud_rig_t& rig ) {
			const hud::option_table_t table = rig.m_hud.registry( ).options( 0 );
			const hud::split_row_t*   rows  = rig.m_hud.splits( );

			// a new attempt with the option off.
			const bool off = rig.m_hud.registry( ).set_value( 0, table.find( "gold_flash" ), 0 );
			rig.m_events.dispatch( cm_timer_stop_event_t{ 1400, 400, false } );
			rig.m_events.dispatch( cm_timer_start_event_t{ 2000 } );
			rig.frame( );
			rig.m_timer.split( "Entry", 2100 );
			rig.frame( );

			return off && rows[ 0 ].m_gold && !rows[ 0 ].m_flash;
		}

		// the sum of best and the gold highlight: a gold lights its row for gold_flash_seconds, a still HUD pushes
		// nothing while it does or after, and the editor has an option for each part.
		bool test_hud_gold( ) {
			hud_rig_t rig;

			if( !rig.start( ) )
				return false;

			// golds from the PB: Entry 1.96, Button 3.05, Exit 4.40.
			std::snprintf( rig.m_state.m_map, sizeof( rig.m_state.m_map ), "sp_a1_intro2" );
			rig.m_events.dispatch( map_loaded_event_t{ "sp_a1_intro2" } );
			rig.m_events.dispatch( level_start_event_t{ "sp_a1_intro2", 1000 } );
			rig.m_events.dispatch( cm_timer_start_event_t{ 1000 } );
			rig.m_state.m_tick = 1000;
			rig.frame( );
			const hud::split_row_t* rows  = rig.m_hud.splits( );
			const bool              ahead = rig.m_hud.split_count( ) == 3 &&
			                   std::strcmp( rig.m_hud.sum_of_best_text( ), "9.41" ) == 0 && !rows[ 0 ].m_flash;

			// Entry in 1.91: a gold, lit up; the sum of best takes its 0.05.
			rig.m_timer.split( "Entry", 1115 );
			rig.frame( );
			const bool gold = rows[ 0 ].m_gold && rows[ 0 ].m_flash &&
			                  std::strcmp( rig.m_hud.sum_of_best_text( ), "9.36" ) == 0;

			// Button 22 ticks slower than its gold: no light.
			rig.m_timer.split( "Button", 1320 );
			rig.frame( );
			const bool slower = !rows[ 1 ].m_gold && !rows[ 1 ].m_flash && rows[ 0 ].m_flash;

			// still: nothing pushed while lit, once when the light goes, then nothing.
			const std::uint64_t lit = rig.m_hud.pushes( );
			rig.frame( );
			const bool    still_lit = rig.m_hud.pushes( ) == lit;
			std::uint32_t frames{ };
			while( rows[ 0 ].m_flash && ++frames < 200 )
				rig.frame( );

			// lit for gold_flash_seconds of 0.016 s frames: 75 from the gold, 2 of them above.
			const bool          faded = !rows[ 0 ].m_flash && rows[ 0 ].m_gold && frames >= 72 && frames <= 74;
			const std::uint64_t after = rig.m_hud.pushes( );
			rig.frame( );
			const bool still = rig.m_hud.pushes( ) == after;

			const bool options = hud_gold_options( rig );

			// the highlight off: the next gold isn't lit.
			const bool unlit = hud_gold_stays_unlit( rig );
			if( !( ahead && gold && slower && still_lit && faded && still && options && unlit ) )
				std::printf( "  ahead=%d gold=%d slower=%d still_lit=%d faded=%d still=%d options=%d unlit=%d "
				             "delta=%s/%s sum=%s frames=%u\n",
				             ahead, gold, slower, still_lit, faded, still, options, unlit, rows[ 0 ].m_delta,
				             rows[ 1 ].m_delta, rig.m_hud.sum_of_best_text( ), frames );

			return ahead && gold && slower && still_lit && faded && still && options && unlit;
		}

		// segment names from the PB's splits, and the finished line.
		bool test_hud_reset_rows( ) {
			attempts::attempt_counts_t counts{ };
			counts.m_attempts    = 12;
			counts.m_finished    = 7;
			counts.m_resets[ 0 ] = 1;
			counts.m_resets[ 2 ] = 3;
			counts.m_resets[ 4 ] = 1;
			const split_t     splits[]{ { "Entry", 118 }, { "Button", 301 } };
			hud::reset_row_t  rows[ 4 ]{ };
			const std::size_t count = hud::reset_rows( counts, splits, 2, rows, 4 );
			const bool named = count == 3 && std::strcmp( rows[ 0 ].m_name, "Entry" ) == 0 && rows[ 0 ].m_count == 1 &&
			                   std::strcmp( rows[ 1 ].m_name, "End" ) == 0 && rows[ 1 ].m_count == 3 &&
			                   std::strcmp( rows[ 2 ].m_name, "Segment 5" ) == 0 &&
			                   hud::reset_rows( counts, splits, 2, rows, 2 ) == 2;

			// without splits: one segment needs no rows; later ones are numbered.
			attempts::attempt_counts_t single{ };
			single.m_resets[ 0 ] = 4;
			const bool unsplit   = hud::reset_rows( single, nullptr, 0, rows, 4 ) == 0 &&
			                     hud::reset_rows( counts, nullptr, 0, rows, 4 ) == 3 &&
			                     std::strcmp( rows[ 0 ].m_name, "Segment 1" ) == 0 &&
			                     std::strcmp( rows[ 1 ].m_name, "Segment 3" ) == 0;

			char       text[ 32 ]{ };
			char       short_text[ 4 ]{ };
			const bool finished = hud::format_finished( counts, text, sizeof( text ) ) > 0 &&
			                      std::strcmp( text, "7 / 12 \xC2\xB7 58%" ) == 0 &&
			                      hud::format_finished( attempts::attempt_counts_t{ }, text, sizeof( text ) ) == 3 &&
			                      std::strcmp( text, "\xE2\x80\x94" ) == 0 &&
			                      hud::format_finished( counts, short_text, sizeof( short_text ) ) == 0 &&
			                      short_text[ 0 ] == '\0';

			return named && unsplit && finished;
		}

		// the attempt element follows the session stats: refreshed once when an
		// attempt is counted, run and practice apart.
		bool test_hud_session( ) {
			hud_rig_t rig;

			if( !rig.start( ) )
				return false;

			std::snprintf( rig.m_state.m_map, sizeof( rig.m_state.m_map ), "sp_a1_intro2" );
			rig.m_events.dispatch( map_loaded_event_t{ "sp_a1_intro2" } );
			rig.m_events.dispatch( level_start_event_t{ "sp_a1_intro2", 1000 } );
			rig.frame( );
			const bool fresh = std::strcmp( rig.m_hud.finished_text( ), "\xE2\x80\x94" ) == 0 &&
			                   rig.m_hud.resets( ) == 0 &&
			                   std::strcmp( rig.m_hud.session_best_text( ), "\xE2\x80\x94" ) == 0;

			// a reset on the way to Button, then a finish in 10.00.
			rig.m_events.dispatch( cm_timer_start_event_t{ 1000 } );
			rig.m_timer.split( "Entry", 1115 );
			rig.m_events.dispatch( restart_event_t{ "sp_a1_intro2", 1200 } );
			rig.frame( );
			const hud::reset_row_t* rows  = rig.m_hud.reset_rows( );
			const bool              reset = std::strcmp( rig.m_hud.finished_text( ), "0 / 1 \xC2\xB7 0%" ) == 0 &&
			                   rig.m_hud.resets( ) == 1 && rig.m_hud.reset_row_count( ) == 1 &&
			                   std::strcmp( rows[ 0 ].m_name, "Button" ) == 0 && rows[ 0 ].m_count == 1;

			// nothing new counted: nothing pushed.
			const std::uint64_t before = rig.m_hud.pushes( );
			rig.frame( );
			const bool idle = rig.m_hud.pushes( ) == before;

			rig.m_events.dispatch( cm_timer_start_event_t{ 2000 } );
			rig.m_events.dispatch( cm_timer_stop_event_t{ 2600, 600, true } );
			rig.frame( );
			const bool finished = std::strcmp( rig.m_hud.finished_text( ), "1 / 2 \xC2\xB7 50%" ) == 0 &&
			                      std::strcmp( rig.m_hud.session_best_text( ), "10.00" ) == 0;

			// practice mode shows its own numbers, and run's come back after.
			rig.m_events.dispatch( mode_changed_event_t{ run_mode_t::practice, run_mode_t::run } );
			const bool practice = std::strcmp( rig.m_hud.finished_text( ), "\xE2\x80\x94" ) == 0 &&
			                      rig.m_hud.resets( ) == 0 && rig.m_hud.reset_row_count( ) == 0;
			rig.m_events.dispatch( mode_changed_event_t{ run_mode_t::run, run_mode_t::practice } );

			const bool run = std::strcmp( rig.m_hud.finished_text( ), "1 / 2 \xC2\xB7 50%" ) == 0 &&
			                 rig.m_hud.resets( ) == 1;
			if( !( fresh && reset && idle && finished && practice && run ) )
				std::printf( "  fresh=%d reset=%d idle=%d finished=%d practice=%d run=%d finished=%s best=%s\n", fresh,
				             reset, idle, finished, practice, run, rig.m_hud.finished_text( ),
				             rig.m_hud.session_best_text( ) );

			return fresh && reset && idle && finished && practice && run;
		}

		// the HUD's own per-frame work with every element on and values
		// changing each frame (time, speed, a key), without the UI's drawing.
		bool test_hud_cost( ) {
			hud_rig_t rig;

			if( !rig.start( ) )
				return false;

			std::snprintf( rig.m_state.m_map, sizeof( rig.m_state.m_map ), "sp_a1_intro2" );
			rig.m_events.dispatch( level_start_event_t{ "sp_a1_intro2", 0 } );
			rig.m_events.dispatch( cm_timer_start_event_t{ 0 } );

			constexpr int frames = 20000;
			const auto    begin  = std::chrono::steady_clock::now( );

			for( int index = 0; index < frames; ++index ) {
				rig.m_state.m_tick              = index;
				rig.m_state.m_player.m_velocity = { 300.0f + static_cast< float >( index % 50 ), 40.0f, 96.0f };
				rig.m_state.m_player.m_buttons  = index % 2 ? button_forward : 0u;
				rig.frame( );
			}

			const double microseconds =
			    std::chrono::duration< double, std::micro >( std::chrono::steady_clock::now( ) - begin ).count( ) /
			    frames;
			std::printf( "  hud update: %.2f us per frame\n", microseconds );

			return microseconds < 100.0;
		}

		// the settings screen's key map: RmlUi key identifiers and mouse
		// buttons to the engine's codes, and names both ways.
		bool test_settings_keys( ) {
			return settings::key_from_ui( 12 ) == 11 && settings::key_from_ui( 37 ) == 36 &&
			       settings::key_from_ui( 2 ) == 1 && settings::key_from_ui( 1 ) == 65 &&
			       settings::key_from_ui( 81 ) == settings::key_escape && settings::key_from_ui( 107 ) == 92 &&
			       settings::key_from_ui( 118 ) == 103 && settings::key_from_ui( 51 ) == 37 &&
			       settings::key_from_ui( 91 ) == 88 && settings::key_from_ui( 138 ) == 79 &&
			       settings::key_from_ui( 0 ) == settings::key_none &&
			       settings::key_from_ui( 200 ) == settings::key_none &&
			       settings::key_from_mouse_button( 0 ) == settings::key_mouse_1 &&
			       settings::key_from_mouse_button( 4 ) == settings::key_mouse_5 &&
			       settings::key_from_mouse_button( 5 ) == settings::key_none &&
			       std::strcmp( settings::engine_key_name( 11 ), "a" ) == 0 &&
			       std::strcmp( settings::engine_key_name( 65 ), "SPACE" ) == 0 &&
			       std::strcmp( settings::engine_key_name( 107 ), "MOUSE1" ) == 0 &&
			       settings::engine_key_name( settings::key_none ) == nullptr &&
			       settings::engine_key_name( 114 ) == nullptr &&
			       std::strcmp( settings::key_display_name( 11 ), "A" ) == 0 &&
			       std::strcmp( settings::key_display_name( settings::key_none ), "Not bound" ) == 0 &&
			       std::strcmp( settings::key_display_name( 76 ), "Page Up" ) == 0 &&
			       std::strcmp( settings::key_display_name( 53 ), "[" ) == 0 && settings::key_named( "SPACE" ) == 65 &&
			       settings::key_named( "mwheeldown" ) == settings::key_wheel_down &&
			       settings::key_named( "a" ) == 11 && settings::key_named( "" ) == settings::key_none &&
			       settings::key_named( "nope" ) == settings::key_none &&
			       settings::key_named( nullptr ) == settings::key_none;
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
			       captured_code( "0", "0", "0" ) == settings::key_mouse_1 &&
			       captured_code( "0", "4", "0" ) == settings::key_mouse_5 &&
			       captured_code( "0", "-1", "-1" ) == settings::key_wheel_up &&
			       captured_code( "0", "-1", "1" ) == settings::key_wheel_down &&
			       captured_code( "0", "-1", "0" ) == settings::key_none &&
			       captured_code( "0", "7", "0" ) == settings::key_none && !capture_input( text, capture ) &&
			       !capture_input( unknown, capture ) && !capture_input( still, capture );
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

		// a config like a real one: two client sections, a mod registered
		// before the second client section, every type.
		void add_settings_fixture( Config& config ) {
			config.add( { "timer_visible", "client", "Timer", "Show the timer", "Shows the timer.",
			              setting_type_t::toggle, 1.0, 0.0, 0.0, nullptr } );
			config.add( { "zeta_enabled", "zeta", "Display", "Show zeta", "A mod setting.", setting_type_t::toggle, 0.0,
			              0.0, 0.0, nullptr } );
			config.add( { "timer_digits", "client", "Timer", "Decimal places", "Digits after the point.",
			              setting_type_t::integer, 3.0, 0.0, 3.0, nullptr } );
			config.add( { "hud_scale", "client", "HUD", "HUD scale", "Scales the HUD.", setting_type_t::decimal, 1.0,
			              0.5, 2.0, nullptr } );
			config.add( { "demo_name", "client", "", "Demo name", "Names demos.", setting_type_t::text, 0.0, 0.0, 0.0,
			              "run" } );
			config.add( { "zeta_restart", "zeta", "Binds", "Restart", "Restarts.", setting_type_t::key, 29.0, 0.0, 0.0,
			              nullptr } );
			config.add( { "alpha_reset", "alpha", "Binds", "Reset alpha", "Another mod.", setting_type_t::key, 29.0,
			              0.0, 0.0, nullptr } );
		}

		// rows as "kind:label" for an order check.
		std::string settings_outline( const settings::SettingsModel& model ) {
			std::string outline;

			for( std::size_t index = 0; index < *model.row_count( ); ++index ) {
				const settings::row_t& row = model.rows( )[ index ];
				outline += std::to_string( row.m_kind ) + ":" + row.m_label + "|";
			}

			return outline;
		}

		// the screen's row of a setting; null when it isn't shown.
		const settings::row_t* row_of( const settings::SettingsModel& model, setting_id_t setting ) {
			for( std::size_t index = 0; index < *model.row_count( ); ++index ) {
				if( model.rows( )[ index ].m_id == static_cast< std::int32_t >( setting ) )
					return &model.rows( )[ index ];
			}

			return nullptr;
		}

		// the list's pages as "id:label".
		std::string pages_outline( const settings::SettingsModel& model ) {
			std::string outline;

			for( std::size_t index = 0; index < model.page_count( ); ++index )
				outline += std::string( model.pages( )[ index ].m_id ) + ":" + model.pages( )[ index ].m_label + "|";

			return outline;
		}

		// the navigation's sections as "index:label".
		std::string sections_outline( const settings::SettingsModel& model ) {
			std::string outline;

			for( std::size_t index = 0; index < *model.section_count( ); ++index ) {
				const settings::section_t& section = model.sections( )[ index ];
				outline += std::to_string( section.m_index ) + ":" + section.m_label + "|";
			}

			return outline;
		}

		// the row with a label in what the model shows now.
		const settings::row_t* settings_row( const settings::SettingsModel& model, const char* label ) {
			for( std::size_t index = 0; index < *model.row_count( ); ++index ) {
				if( std::strcmp( model.rows( )[ index ].m_label, label ) == 0 )
					return &model.rows( )[ index ];
			}

			return nullptr;
		}

		// the client's sections go on the layout's pages in order, unknown ones on General, and mods' rows on Mods.
		// a page shows all its sections under headings: picking one scrolls there, the scroll spy only moves the
		// highlight.
		bool mods_page_lists_mods( Config& config ) {
			settings::SettingsModel mods( config, true );

			return mods.show_page( "mods" ) && sections_outline( mods ) == "0:alpha|1:zeta|" &&
			       settings_outline( mods ) ==
			           "0:alpha|1:Binds|2:Reset alpha|0:zeta|1:Display|2:Show zeta|1:Binds|2:Restart|" &&
			       mods.rows( )[ 3 ].m_anchor == 1 && mods.rows( )[ 4 ].m_anchor == -1 &&
			       mods.show_page( "mods", "zeta" ) &&
			       settings_outline( mods ) == "0:zeta|1:Display|2:Show zeta|1:Binds|2:Restart|" &&
			       !mods.show_page( "mods", "nobody" ) && !mods.show_page( "mods", "client" ) &&
			       mods.has_rows( "alpha" ) && !mods.has_rows( "nobody" ) && !mods.has_rows( "client" );
		}

		bool test_settings_sections( ) {
			Config config;
			add_settings_fixture( config );
			config.add( { "fullgame_splits", "client", "Fullgame", "Split per chapter", "Splits per chapter.",
			              setting_type_t::toggle, 0.0, 0.0, 0.0, nullptr } );

			// the client's keys are game binds on the Controls page: a
			// client key setting, like the old ones kept to move them there,
			// is never listed.
			config.add( { "restart_key", "client", "Challenge mode", "Restart", "An old key.", setting_type_t::key,
			              28.0, 0.0, 0.0, nullptr } );
			settings::SettingsModel model( config );
			model.rebuild( );

			const bool pages = pages_outline( model ) == "timer:Timer & splits|hud:HUD & crosshair|general:General|";
			const bool first = model.page( ) == 0 && model.selected( ) == 0 &&
			                   sections_outline( model ) == "0:Timer|1:Fullgame|" &&
			                   settings_outline( model ) ==
			                       "0:Timer|2:Show the timer|2:Decimal places|0:Fullgame|2:Split per chapter|";
			const bool anchor = model.rows( )[ 0 ].m_anchor == 0 && model.rows( )[ 1 ].m_anchor == -1 &&
			                    model.rows( )[ 3 ].m_anchor == 1 && model.sections( )[ 1 ].m_row == 3;

			// a section: highlighted, and the list asked to scroll there smoothly.
			const std::int32_t serial = model.jump_serial( );
			const bool         picked = model.select( 1 ) && model.selected( ) == 1 && model.jump_section( ) == 1 &&
			                    model.jump_row( ) == -1 && !model.jump_instant( ) &&
			                    model.jump_serial( ) == serial + 1 && !model.select( 2 ) && model.selected( ) == 1;

			// the scroll shows another: only the highlight follows.
			const bool spied = model.spied( 0 ) && model.selected( ) == 0 && model.jump_serial( ) == serial + 1 &&
			                   !model.spied( 0 ) && !model.spied( 2 ) && model.selected( ) == 0;

			// another page starts at its top at once.
			const bool hud = model.select_page( 1 ) && model.page( ) == 1 && model.selected( ) == 0 &&
			                 settings_outline( model ) == "0:HUD|2:HUD scale|" && model.jump_instant( ) &&
			                 model.jump_section( ) == 0 && model.jump_serial( ) == serial + 2;
			const bool out = !model.select_page( 3 ) && model.page( ) == 1;

			const bool mod = mods_page_lists_mods( config );

			// a new section keeps the page by id and the highlight by name.
			model.select_page( 0 );
			model.select( 1 );
			config.add( { "timer_extra", "client", "Challenge mode", "Margin", "A margin.", setting_type_t::toggle, 0.0,
			              0.0, 0.0, nullptr } );
			model.rebuild( );
			const bool kept = model.page( ) == 0 && model.selected( ) == 2 &&
			                  sections_outline( model ) == "0:Timer|1:Challenge mode|2:Fullgame|" &&
			                  settings_row( model, "Margin" ) && !settings_row( model, "Restart" );

			// a setting found elsewhere: its page at once, its section, its row kept in view.
			const setting_id_t scale    = config.find( "hud_scale" );
			const bool         revealed = model.reveal( scale ) && model.page( ) == 1 && model.selected( ) == 0 &&
			                      model.jump_instant( ) && settings_row( model, "HUD scale" ) &&
			                      model.jump_row( ) == settings_row( model, "HUD scale" )->m_index &&
			                      model.reveal( config.find( "fullgame_splits" ) ) && model.page( ) == 0 &&
			                      model.selected( ) == 2 && model.reveal( config.find( "timer_digits" ) ) &&
			                      model.selected( ) == 0 && !model.jump_instant( ) &&
			                      !model.reveal( config.find( "restart_key" ) );

			return pages && first && anchor && picked && spied && hud && mod && out && kept && revealed;
		}

		// the section a row of a setting's own section is shown under.
		std::string section_shown( const char* name, const char* section ) {
			const setting_info_t info{ name, "client", section, "A row", "", setting_type_t::toggle,
			                           0.0,  0.0,      0.0,     nullptr };

			return settings::shown_section( info );
		}

		// the layout: a feature's section moved whole, single rows
		// moved out of a long one, and the page of each, with an unknown
		// section on General.
		bool test_settings_layout( ) {
			const bool moved = section_shown( "feature_funnel_into_portals", "Movement" ) == "Run" &&
			                   section_shown( "guest_bookmarks", "Practice" ) == "Savestates & bookmarks" &&
			                   section_shown( "feature_prevent_ehm", "Fixes" ) == "EHM" &&
			                   section_shown( "ehm_slot", "Practice" ) == "EHM" &&
			                   section_shown( "feature_triggers", "Triggers" ) == "Custom splits" &&
			                   section_shown( "feature_pb_ghost", "Challenge mode" ) == "Challenge mode" &&
			                   section_shown( "practice_other", "Practice" ) == "Practice tools" &&
			                   section_shown( "feature_trigger_view", "Triggers" ) == "Trigger tools" &&
			                   section_shown( "feature_shadow_cache", "Rendering" ) == "Rendering" &&
			                   section_shown( "console_height", "Console" ) == "Console" &&
			                   section_shown( "demo_name", "" ) == "General";
			const bool paged =
			    settings::section_page( "Custom splits" ) == 0 && settings::section_page( "Practice tools" ) == 1 &&
			    settings::section_page( "Crosshair" ) == 2 && settings::section_page( "Leaderboards" ) == 3 &&
			    settings::section_page( "Fixes" ) == 4 && settings::section_page( "Frame rate & latency" ) == 4 &&
			    settings::section_page( "Loading" ) == 4 &&
			    settings::section_page( "Console" ) == settings::general_page &&
			    settings::section_page( "Something new" ) == settings::general_page &&
			    settings::section_page( nullptr ) == settings::general_page;
			const bool order = settings::section_rank( "Timer" ) < settings::section_rank( "Fullgame" ) &&
			                   settings::section_rank( "Updates" ) < settings::section_rank( "Something new" ) &&
			                   std::string( settings::layout_pages[ settings::mods_page ].m_id ) == "mods" &&
			                   settings::layout_pages[ settings::mods_page ].m_game;

			// the navigation: the game's pages first, the client's by use, About last,
			// a page nobody named just before it, and every list page in it; the
			// Session settings panel's page is in no navigation.
			const auto rank = []( const char* id ) { return settings::nav_rank( id ); };
			const bool nav  = rank( "video" ) < rank( "audio" ) && rank( "audio" ) < rank( "controls" ) &&
			                 rank( "controls" ) < rank( "hud" ) && rank( "hud" ) < rank( "timer" ) &&
			                 rank( "timer" ) < rank( "demos" ) && rank( "demos" ) < rank( "practice" ) &&
			                 rank( "practice" ) < rank( "triggers" ) && rank( "triggers" ) < rank( "custom_actions" ) &&
			                 rank( "custom_actions" ) < rank( "performance" ) &&
			                 rank( "performance" ) < rank( "mods" ) && rank( "mods" ) < rank( "modpacks" ) &&
			                 rank( "modpacks" ) < rank( "general" ) && rank( "general" ) < rank( "about" ) &&
			                 rank( "mod_settings" ) == rank( "about" ) && rank( "unknown page" ) == rank( "about" ) &&
			                 rank( nullptr ) == rank( "about" );
			bool listed = true;

			for( const settings::layout_page_t& page : settings::layout_pages )
				listed = listed && ( std::strcmp( page.m_id, settings::session_page_id ) == 0 ||
				                     settings::nav_rank( page.m_id ) < settings::nav_count - 1 );

			return moved && paged && order && nav && listed;
		}

		// a popup kept on screen: under its button while it fits, else
		// above it, else as low as fits, never past the top margin.
		bool test_popup_top( ) {
			// a 36-high button with its 200-high popup 4 under it, 720 high, 12 margins.
			return popup_top( 100.0f, 140.0f, 4.0f, 200.0f, 720.0f, 12.0f ) == 140.0f &&
			       popup_top( 600.0f, 640.0f, 4.0f, 200.0f, 720.0f, 12.0f ) == 396.0f &&
			       popup_top( 300.0f, 340.0f, 4.0f, 500.0f, 720.0f, 12.0f ) == 208.0f &&
			       popup_top( 300.0f, 340.0f, 4.0f, 800.0f, 720.0f, 12.0f ) == 12.0f &&
			       popup_top( 500.0f, 504.0f, 4.0f, 204.0f, 720.0f, 12.0f ) == 504.0f;
		}

		// the scroll spy: which section a scroll position shows, where
		// a jump scrolls to, and reports held while a jump runs.
		bool test_scroll_spy( ) {
			// three sections at 0, 400 and 900 in 1200 of content, 500 in view.
			const float tops[]{ 0.0f, 400.0f, 900.0f };
			const bool  spied = spied_section( tops, 3, 0.0f, 500.0f, 1200.0f ) == 0 &&
			                   spied_section( tops, 3, 200.0f, 500.0f, 1200.0f ) == 0 &&
			                   spied_section( tops, 3, 240.0f, 500.0f, 1200.0f ) == 1 &&
			                   spied_section( tops, 3, 600.0f, 500.0f, 1200.0f ) == 1 &&
			                   spied_section( tops, 3, 700.0f, 500.0f, 1200.0f ) == 2 &&
			                   spied_section( tops, 3, 0.0f, 500.0f, 400.0f ) == -1 &&
			                   spied_section( nullptr, 0, 0.0f, 500.0f, 1200.0f ) == -1;

			// short sections at the end: the end of the list reaches the last.
			const float short_tops[]{ 0.0f, 800.0f, 1000.0f };
			const bool  end = spied_section( short_tops, 3, 400.0f, 500.0f, 1200.0f ) == 0 &&
			                 spied_section( short_tops, 3, 700.0f, 500.0f, 1200.0f ) == 2;

			// a heading to the top, a row under it kept in view, both kept in range.
			const bool jumps = jump_top( 400.0f, false, 0.0f, 0.0f, 500.0f, 1200.0f ) == 400.0f &&
			                   jump_top( 1000.0f, false, 0.0f, 0.0f, 500.0f, 1200.0f ) == 700.0f &&
			                   jump_top( 100.0f, true, 300.0f, 380.0f, 500.0f, 1200.0f ) == 100.0f &&
			                   jump_top( 100.0f, true, 700.0f, 780.0f, 500.0f, 1200.0f ) == 280.0f &&
			                   jump_top( 100.0f, true, 700.0f, 1300.0f, 500.0f, 2000.0f ) == 700.0f &&
			                   jump_top( 0.0f, false, 0.0f, 0.0f, 500.0f, 300.0f ) == 0.0f;

			// scrolling reports each change once.
			ScrollSpy  spy;
			const bool follows = spy.update( 10.0f, 0 ) == 0 && spy.update( 20.0f, 0 ) == -1 &&
			                     spy.update( 300.0f, 1 ) == 1 && spy.update( 310.0f, -1 ) == -1;

			// a jump: nothing while it moves, nor when it lands; then the scroll is followed again.
			spy.jump( 900.0f );
			const bool held = spy.jumping( ) && spy.update( 400.0f, 1 ) == -1 && spy.update( 700.0f, 2 ) == -1 &&
			                  spy.update( 900.0f, 2 ) == -1 && !spy.jumping( ) && spy.update( 880.0f, 2 ) == -1 &&
			                  spy.update( 500.0f, 1 ) == 1;

			// a jump the player stops short of its target settles once the list keeps still.
			spy.jump( 0.0f );
			bool stopped = spy.update( 450.0f, 1 ) == -1;

			for( int update = 0; update < ScrollSpy::settle_updates; ++update )
				stopped = stopped && spy.jumping( ) && spy.update( 450.0f, 1 ) == -1;

			stopped = stopped && !spy.jumping( ) && spy.update( 100.0f, 0 ) == 0;

			return spied && end && jumps && follows && held && stopped;
		}

		// values as text, ranges and a key conflict.
		bool test_settings_rows( ) {
			Config config;
			add_settings_fixture( config );
			settings::SettingsModel model( config );
			model.rebuild( );

			const settings::row_t* shown  = settings_row( model, "Show the timer" );
			const settings::row_t* digits = settings_row( model, "Decimal places" );
			const bool             timer = shown && shown->m_on && std::strcmp( shown->m_value, "On" ) == 0 && digits &&
			                   std::strcmp( digits->m_value, "3" ) == 0 &&
			                   std::strcmp( digits->m_range, "0 to 3" ) == 0;
			model.select_page( 1 );
			const settings::row_t* scale = settings_row( model, "HUD scale" );
			const bool             hud   = scale && std::strcmp( scale->m_value, "1" ) == 0 &&
			                 std::strcmp( scale->m_range, "0.5 to 2" ) == 0;
			model.select_page( 2 );
			const settings::row_t* name    = settings_row( model, "Demo name" );
			const bool             general = name && std::strcmp( name->m_value, "run" ) == 0;

			// the mods' rows, on Mods.
			settings::SettingsModel mods( config, true );
			mods.show_page( "mods" );
			const settings::row_t* restart = settings_row( mods, "Restart" );
			const bool binds = restart && std::strcmp( restart->m_value, "S" ) == 0 && restart->m_conflict &&
			                   std::strcmp( restart->m_note, "Also bound to Reset alpha" ) == 0;
			const settings::row_t* reset = settings_row( mods, "Reset alpha" );

			return timer && hud && general && binds && reset && reset->m_conflict;
		}

		// a feature row's problem among the client's errors, without the
		// row's name; a group's problem for the group's rows.
		bool test_feature_reason( ) {
			const std::vector< std::string > errors{ "hold_fov_extra: not this one", "hold_fov: the reset wasn't found",
			                                         "hud unavailable: the UI can't draw",
			                                         "performance fixes: no signatures for this OS yet" };
			const char*                      fov         = settings::feature_reason( feature_t::hold_fov, errors );
			const char*                      hud         = settings::feature_reason( feature_t::hud, errors );
			const char*                      performance = settings::feature_reason( feature_t::shadow_cache, errors );

			return fov && std::strcmp( fov, "the reset wasn't found" ) == 0 && hud &&
			       std::strcmp( hud, "the UI can't draw" ) == 0 && performance &&
			       std::strcmp( performance, "no signatures for this OS yet" ) == 0 &&
			       !settings::feature_reason( feature_t::pb_ghost, errors ) &&
			       !settings::feature_reason( feature_t::count, errors );
		}

		// the client behind the feature rows: its values, its mode and what it was told to apply.
		struct feature_client_t {
			feature_values_t          m_values{ default_features( ) };
			run_mode_t                m_mode{ run_mode_t::run };
			int                       m_applied{ };
			settings::FeatureSettings m_rows;

			static void apply( void* context, feature_t which, int value, bool ) {
				feature_client_t& self = *static_cast< feature_client_t* >( context );

				self.m_values[ static_cast< std::size_t >( which ) ] = value;
				++self.m_applied;
			}

			// auto demos is the one row that couldn't start.
			static bool available( void*, feature_t which ) {
				return which != feature_t::auto_demos;
			}

			static const char* reason( void*, feature_t which ) {
				return which == feature_t::auto_demos ? "the demo hook wasn't found" : nullptr;
			}

			static run_mode_t mode( void* context ) {
				return static_cast< feature_client_t* >( context )->m_mode;
			}

			// what Fixes::set_performance does through the client: every
			// performance row to 0, or back to its default.
			static void set_performance( void* context, bool on ) {
				feature_client_t& self = *static_cast< feature_client_t* >( context );

				for( std::size_t index = 0; index < feature_count; ++index ) {
					if( feature_table[ index ].m_group != feature_group_t::performance )
						continue;

					self.m_values[ index ] = on ? feature_table[ index ].m_default : 0;
					self.m_rows.set( static_cast< feature_t >( index ), self.m_values[ index ] );
				}
			}

			bool install( Config& config ) {
				settings::FeatureSettings::sources_t sources{ };
				sources.m_context         = this;
				sources.m_apply           = apply;
				sources.m_available       = available;
				sources.m_reason          = reason;
				sources.m_mode            = mode;
				sources.m_set_performance = set_performance;

				return m_rows.install( config, sources );
			}
		};

		// which features get a setting, and where each one stands.
		bool feature_rows_listed( Config& config, const feature_client_t& client ) {

			// a setting per row a player switches; none that would switch off
			// the way into the menus, nor for a fix or menu takeover with no
			// downside. every saved value went to the client.
			std::size_t listed = 0;

			for( std::size_t index = 0; index < feature_count; ++index )
				listed += settings::FeatureSettings::listed( static_cast< feature_t >( index ) ) ? 1 : 0;

			const setting_id_t ghost = config.find( "feature_pb_ghost" );
			const setting_id_t rate  = config.find( "feature_partner_view_fps" );
			bool               ok = ghost != invalid_setting && config.find( "feature_main_menu" ) == invalid_setting &&
			          config.find( "feature_settings_screen" ) == invalid_setting &&
			          config.find( "feature_pause_menu" ) == invalid_setting &&
			          client.m_applied == static_cast< int >( listed ) && listed == feature_count - 26;
			const setting_info_t* rate_info = config.info( rate );
			ok = ok && rate_info && rate_info->m_type == setting_type_t::integer && rate_info->m_maximum == 1000.0 &&
			     std::strcmp( rate_info->m_section, "Rendering" ) == 0 &&
			     std::strcmp( config.info( ghost )->m_description, "Race the run your splits compare against." ) == 0;

			// each switch with the settings it belongs to.
			ok = ok && std::strcmp( config.info( ghost )->m_section, "Challenge mode" ) == 0 &&
			     std::strcmp( config.info( config.find( "feature_cm_timer" ) )->m_section, "Timer" ) == 0 &&
			     std::strcmp( config.info( config.find( "feature_trigger_view" ) )->m_section, "Triggers" ) == 0 &&
			     config.find( "feature_trigger_editor" ) == invalid_setting &&
			     std::strcmp( config.info( config.find( "feature_auto_demos" ) )->m_section, "Demos" ) == 0 &&
			     config.find( "feature_hold_fov" ) == invalid_setting &&
			     config.find( "feature_hold_viewmodel_fov" ) == invalid_setting &&
			     config.find( "feature_hide_coop_score" ) == invalid_setting &&
			     config.find( "feature_hide_sar_chat" ) == invalid_setting &&
			     config.find( "feature_ugc_download_guard" ) == invalid_setting &&
			     config.find( "feature_modpacks" ) == invalid_setting &&
			     config.find( "feature_console" ) == invalid_setting &&
			     config.find( "feature_chat_takeover" ) == invalid_setting &&
			     config.find( "feature_hide_stock_menu" ) == invalid_setting &&
			     config.find( "feature_loading_screen" ) == invalid_setting &&
			     config.find( "feature_hide_cm_popup" ) == invalid_setting &&
			     config.find( "feature_coop_lobby" ) == invalid_setting &&
			     config.find( "feature_fix_viewmodel" ) == invalid_setting &&
			     config.find( "feature_send_heavy_entities" ) == invalid_setting;

			// the two fixes the speedrun moderators want switchable.
			for( const char* fix : { "feature_keep_steam_logon", "feature_frametime_uncap" } ) {
				const setting_info_t* info = config.info( config.find( fix ) );
				ok = ok && info && info->m_type == setting_type_t::toggle && info->m_default == 1.0 &&
				     std::strcmp( info->m_section, "Fixes" ) == 0;
			}

			return ok;
		}

		// the player's edits reach the client, and locked rows take none.
		bool feature_rows_edit( Config& config, feature_client_t& client, settings::SettingsModel& model ) {
			settings::FeatureSettings& rows  = client.m_rows;
			const setting_id_t         ghost = config.find( "feature_pb_ghost" );

			// the player's edit, through the settings list.
			model.reveal( ghost );
			bool ok = model.toggle( ghost ) &&
			          client.m_values[ static_cast< std::size_t >( feature_t::pb_ghost ) ] == 1;

			// p2sr_feature: the setting follows, nothing is applied again.
			const int applied = client.m_applied;
			ok = ok && rows.set( feature_t::pb_ghost, 0 ) && !config.toggle( ghost ) && client.m_applied == applied &&
			     !rows.set( feature_t::main_menu, 0 );

			// a row that couldn't start: locked, with why.
			model.reveal( config.find( "feature_auto_demos" ) );
			const settings::row_t* demos = settings_row( model, "Auto demos" );
			ok                           = ok && demos && demos->m_locked &&
			     std::strcmp( demos->m_note, "Unavailable: the demo hook wasn't found" ) == 0 &&
			     !model.toggle( config.find( "feature_auto_demos" ) );

			// a practice tool: locked in run mode, free in practice mode.
			settings::SettingsModel session( config, true );
			session.set_row_state( &settings::FeatureSettings::row_state, &rows );
			session.show_page( settings::session_page_id );
			const settings::row_t* funnel = settings_row( session, "Funnel into portals" );
			ok                            = ok && funnel && funnel->m_locked;
			client.m_mode                 = run_mode_t::practice;
			session.rebuild( );
			funnel = settings_row( session, "Funnel into portals" );
			ok     = ok && funnel && !funnel->m_locked && !funnel->m_note[ 0 ] &&
			     session.toggle( config.find( "feature_funnel_into_portals" ) );

			return ok;
		}

		bool feature_rows_approved( Config& config, feature_client_t& client, settings::SettingsModel& model ) {
			settings::FeatureSettings& rows = client.m_rows;

			// rows approved for runs have no note: the portal gun's shadow
			// (on Video) and the performance fixes.
			settings::SettingsModel video( config, true );
			video.set_row_state( &settings::FeatureSettings::row_state, &rows );
			const settings::row_t* shadow =
			    video.show_page( "video" ) ? settings_row( video, "No shadows on the portal gun" ) : nullptr;
			bool ok = shadow && !shadow->m_locked && !shadow->m_note[ 0 ] &&
			          !model.reveal( config.find( "feature_no_viewmodel_shadow" ) );
			model.reveal( config.find( "performance_rendering" ) );
			const settings::row_t* cache = settings_row( model, "Faster rendering" );
			ok                           = ok && cache && !cache->m_locked && !cache->m_note[ 0 ] &&
			     !settings_row( model, "Shadow receiver cache" );

			return ok;
		}

		// the rows that switch several rows at once.
		bool feature_group_rows( Config& config, feature_client_t& client, settings::SettingsModel& model ) {
			settings::FeatureSettings& rows = client.m_rows;
			const setting_id_t         rate = config.find( "feature_partner_view_fps" );

			// a group's row: off switches each of its rows off, and it
			// follows them (one row on is on again); the other rows keep theirs.
			const setting_id_t faster = config.find( "performance_rendering" );
			const setting_id_t loads  = config.find( "performance_loading" );
			bool               ok = faster != invalid_setting && loads != invalid_setting && config.toggle( faster ) &&
			          model.toggle( faster ) && !config.toggle( faster ) &&
			          !config.toggle( config.find( "feature_shadow_cache" ) ) &&
			          !config.toggle( config.find( "feature_shadow_depth_reuse" ) ) &&
			          client.m_values[ static_cast< std::size_t >( feature_t::multicore ) ] == 0 &&
			          config.toggle( loads ) && config.toggle( config.find( "feature_load_uncap" ) );
			ok = ok && rows.set( feature_t::multicore, 1 ) && config.toggle( faster ) &&
			     rows.set( feature_t::multicore, 0 ) && !config.toggle( faster ) && model.toggle( faster ) &&
			     config.toggle( faster ) &&
			     client.m_values[ static_cast< std::size_t >( feature_t::occlusion_skip ) ] == 1;

			// a locked row can't be reset either.
			ok = ok && !model.reset( config.find( "feature_auto_demos" ) );

			// the switch for all performance rows: off switches every one
			// off, and it follows the rows (one row on is on again).
			const setting_id_t all     = config.find( settings::FeatureSettings::performance_setting );
			const auto         rate_at = static_cast< std::size_t >( feature_t::partner_view_fps );
			model.reveal( all );
			const settings::row_t* all_row = settings_row( model, "All performance fixes" );
			ok = ok && all != invalid_setting && all_row && !all_row->m_locked && !all_row->m_note[ 0 ] &&
			     config.toggle( all ) && model.toggle( all ) && !config.toggle( all ) &&
			     client.m_values[ rate_at ] == 0 && config.integer( rate ) == 0 &&
			     !config.toggle( config.find( "feature_shadow_cache" ) );
			ok = ok && rows.set( feature_t::shadow_cache, 1 ) && config.toggle( all ) &&
			     rows.set( feature_t::shadow_cache, 0 ) && !config.toggle( all ) && model.toggle( all ) &&
			     config.toggle( all ) && client.m_values[ rate_at ] == 120 && config.integer( rate ) == 120;

			// a rate up to 1000 walks the frame rates and takes a typed value.
			model.reveal( rate );
			const settings::row_t* rate_row = settings_row( model, "Partner view rate" );
			ok = ok && rate_row && model.step( rate, 1 ) && config.integer( rate ) == 144 &&
			     model.set_value( rate, "130" ) && config.integer( rate ) == 130 && model.step( rate, -1 ) &&
			     config.integer( rate ) == 120 && client.m_values[ rate_at ] == 120;

			return ok;
		}

		bool feature_section_lock( Config& config, feature_client_t& client, settings::SettingsModel& model ) {
			settings::FeatureSettings& rows  = client.m_rows;
			const setting_id_t         ghost = config.find( "feature_pb_ghost" );

			// a section locked while a map is loaded: its feature rows
			// and plain options are locked, the note is the heading's once, a bind can't hold
			// them, the other rows stay free, and unlocking frees them again.
			const setting_info_t arm{ "test_arm", "client", "Crosshair", "Arm length", "", setting_type_t::integer,
			                          6.0,        0.0,      64.0,        nullptr };
			const setting_id_t   arm_id    = config.add( arm );
			const setting_id_t   crosshair = config.find( "feature_custom_crosshair" );
			const char*          note      = "Locked while a map is loaded: change it from the main menu";
			rows.lock_section( "Crosshair", note );
			model.reveal( crosshair );
			model.reveal( arm_id );
			const settings::row_t* crosshair_row = settings_row( model, "Custom crosshair" );
			const settings::row_t* arm_row       = settings_row( model, "Arm length" );
			char                   heading_note[ 96 ]{ };
			char                   other_note[ 96 ]{ };
			settings::FeatureSettings::heading_state( &rows, "Crosshair", heading_note, sizeof( heading_note ) );
			settings::FeatureSettings::heading_state( &rows, "HUD", other_note, sizeof( other_note ) );
			bool ok = crosshair_row && crosshair_row->m_locked && !crosshair_row->m_note[ 0 ] && arm_row &&
			          arm_row->m_locked && !arm_row->m_note[ 0 ] && std::strcmp( heading_note, note ) == 0 &&
			          !other_note[ 0 ] && !model.toggle( crosshair ) && !model.set_value( arm_id, "9" ) &&
			          config.integer( arm_id ) == 6 && rows.section_lock( feature_t::custom_crosshair ) == note &&
			          rows.section_lock( feature_t::crosshair_pixels ) == note &&
			          !rows.section_lock( feature_t::pb_ghost ) && !rows.hold( crosshair, settings::hold_t::on ) &&
			          model.toggle( ghost );
			rows.lock_section( nullptr, nullptr );
			model.rebuild( );
			crosshair_row = settings_row( model, "Custom crosshair" );
			ok            = ok && crosshair_row && !crosshair_row->m_locked && !rows.section_lock( arm_id ) &&
			     model.set_value( arm_id, "9" ) && config.integer( arm_id ) == 9;

			return ok;
		}

		// a setting per feature row, what the player and p2sr_feature change, and the locks.
		bool test_feature_settings( ) {
			Config           config;
			feature_client_t client;

			if( !client.install( config ) || !feature_rows_listed( config, client ) )
				return false;

			// one list on the client's row state, as the screen has it.
			settings::SettingsModel model( config );
			model.set_row_state( &settings::FeatureSettings::row_state, &client.m_rows );

			const bool all = feature_rows_edit( config, client, model ) &&
			                 feature_rows_approved( config, client, model ) &&
			                 feature_group_rows( config, client, model ) &&
			                 feature_section_lock( config, client, model );
			client.m_rows.remove( );

			return all;
		}

		// a client with every row available, in practice mode. its switch for the performance rows only tells the
		// rows, so m_values holds what was applied.
		struct queue_client_t {
			feature_values_t          m_values{ default_features( ) };
			settings::FeatureSettings m_rows;

			static void apply( void* context, feature_t which, int value, bool ) {
				static_cast< queue_client_t* >( context )->m_values[ static_cast< std::size_t >( which ) ] = value;
			}

			static bool available( void*, feature_t ) {
				return true;
			}

			static run_mode_t mode( void* ) {
				return run_mode_t::practice;
			}

			static void set_performance( void* context, bool on ) {
				queue_client_t& self = *static_cast< queue_client_t* >( context );

				for( std::size_t index = 0; index < feature_count; ++index ) {
					if( feature_table[ index ].m_group == feature_group_t::performance )
						self.m_rows.set( static_cast< feature_t >( index ), on ? feature_table[ index ].m_default : 0 );
				}
			}

			bool install( Config& config ) {
				settings::FeatureSettings::sources_t sources{ };
				sources.m_context         = this;
				sources.m_apply           = apply;
				sources.m_available       = available;
				sources.m_mode            = mode;
				sources.m_set_performance = set_performance;

				return m_rows.install( config, sources );
			}
		};

		// the row offers 1 to 2 (1 is the game's own depth): 0 is made 1, and at 1 it counts as off for the
		// switch for every performance row.
		bool test_render_queue_minimum( ) {
			queue_client_t client;

			// a config that saved 0.
			TempFolder folder{ "render_queue_minimum" };
			write_file( folder.file( config_file_name ), "version = 2\nfeature_frame_queue_depth = 0\n" );
			Config                     config;
			settings::FeatureSettings& rows = client.m_rows;
			bool                       ok   = config.load( folder.path( ) ) && client.install( config );

			// the row runs from 1 to 2, and the 0 loaded as 1.
			const auto            at   = static_cast< std::size_t >( feature_t::frame_queue_depth );
			const setting_id_t    row  = config.find( "feature_frame_queue_depth" );
			const setting_id_t    all  = config.find( settings::FeatureSettings::performance_setting );
			const setting_info_t* info = config.info( row );
			ok = ok && info && info->m_minimum == 1.0 && info->m_maximum == 2.0 && config.integer( row ) == 1 &&
			     client.m_values[ at ] == 1;

			// p2sr_feature and the switch for every performance row: 0 is 1,
			// and the switch reads off with the row at 1.
			ok = ok && rows.set( feature_t::frame_queue_depth, 2 ) && config.integer( row ) == 2 &&
			     rows.set( feature_t::frame_queue_depth, 0 ) && config.integer( row ) == 1 &&
			     client.m_values[ at ] == 1 && !config.set_integer( row, 0 ) && config.integer( row ) == 1;
			ok = ok && rows.set( feature_t::frame_queue_depth, 2 ) && config.toggle( all ) &&
			     config.set_toggle( all, false ) && !config.toggle( all ) && config.integer( row ) == 1 &&
			     client.m_values[ at ] == 1 && config.set_toggle( all, true ) && config.toggle( all ) &&
			     config.integer( row ) == 1;

			// Reset goes back to the default, 1.
			ok = ok && rows.set( feature_t::frame_queue_depth, 2 ) && config.reset( row ) &&
			     config.integer( row ) == 1 && client.m_values[ at ] == 1;
			rows.remove( );

			return ok;
		}

		// search results as "kind:label|" for an order check.
		std::string search_outline( const settings::SettingsSearch& search ) {
			std::string outline;

			for( std::size_t index = 0; index < *search.result_count( ); ++index ) {
				const settings::search_result_t& result = search.results( )[ index ];
				outline += std::to_string( result.m_kind ) + ":" + result.m_label + "|";
			}

			return outline;
		}

		// a made-up Video page for the search: two sub-sections.
		void video_entries( void*, settings::search_add_fn_t add, void* sink ) {
			add( sink, { "Resolution", "The size the game draws at.", "Display", "mat_setvideomode", 0, 10 } );
			add( sink, { "Display mode", "Fullscreen, windowed or borderless.", "Display", nullptr, 0, 11 } );
			add( sink, { "Brightness", "How bright the game is.", "Picture", "mat_monitorgamma", 1, 12 } );
		}

		// more rows than the results hold.
		void endless_entries( void*, settings::search_add_fn_t add, void* sink ) {
			for( std::int32_t index = 0; index < 400; ++index )
				add( sink, { "Same row", nullptr, "Rows", nullptr, 0, index } );
		}

		// every page of a settings list, for the search.
		void list_entries( void* context, settings::search_add_fn_t add, void* sink ) {
			const settings::SettingsModel& list = *static_cast< const settings::SettingsModel* >( context );

			for( std::size_t page = 0; page < list.page_count( ); ++page )
				list.search_entries( page, add, sink );
		}

		// the list's own rows as a search source: every page's, in order.
		settings::search_source_t list_source( const settings::SettingsModel& model ) {
			settings::search_source_t source{ };
			source.m_entries = list_entries;
			source.m_context = const_cast< settings::SettingsModel* >( &model );
			return source;
		}

		// a query over the test's four pages, as an outline.
		std::string run_search( settings::SettingsSearch& search, const settings::search_page_t* pages,
		                        const char* query ) {
			search.run( query, pages, 4 );
			return search_outline( search );
		}

		bool search_matches_words( settings::SettingsSearch& search, const settings::search_page_t* pages ) {
			// a word of a description, in any case.
			const bool description = run_search( search, pages, "SCALES" ) == "0:Client|1:HUD|2:HUD scale|" &&
			                         search.searching( ) && search.matches( ) == 1;

			// a mod's rows sit under its name.
			const bool owner     = run_search( search, pages, "zeta" ) == "0:Mods|1:zeta|2:Show zeta|2:Restart|";
			const bool pages_too = run_search( search, pages, "resolution" ) == "0:Video|1:Display|2:Resolution|" &&
			                       run_search( search, pages, "mat_monitor" ) == "0:Video|1:Picture|2:Brightness|" &&
			                       run_search( search, pages, "video" ) ==
			                           "0:Video|1:Display|2:Resolution|2:Display mode|1:Picture|2:Brightness|";

			// every word counts, in any order and field.
			const bool words = run_search( search, pages, "hud scale" ) == "0:Client|1:HUD|2:HUD scale|" &&
			                   run_search( search, pages, "  scale   HUD " ) == "0:Client|1:HUD|2:HUD scale|" &&
			                   run_search( search, pages, "hud nothing" ).empty( );

			// a page without rows of its own is found by its name.
			const bool page  = run_search( search, pages, "trig" ) == "0:Triggers|2:Open the Triggers page|";
			const bool every = run_search( search, pages, "e" )
			                           .rfind( "0:Client|1:Timer|2:Show the timer|2:Decimal places|1:HUD|", 0 ) == 0 &&
			                   search_outline( search ).find( "0:Video|" ) != std::string::npos;

			// nothing matches: still searching, no results.
			const bool none = run_search( search, pages, "nothing like this" ).empty( ) && search.searching( ) &&
			                  search.matches( ) == 0 && !search.first_match( );

			return description && owner && pages_too && words && page && every && none;
		}

		bool search_knows_its_matches( settings::SettingsSearch& search, const settings::search_page_t* pages,
		                               const Config& config ) {

			// the results know where each match is.
			run_search( search, pages, "brightness" );
			const settings::search_result_t* first = search.first_match( );
			const bool found = first && first->m_index == 2 && first->m_page == 0 && first->m_section_index == 1 &&
			                   first->m_item == 12 && !search.match( 0 ) && search.match( 2 ) == first &&
			                   std::strcmp( first->m_description, "How bright the game is." ) == 0;
			run_search( search, pages, "Decimal" );
			const settings::search_result_t* digits = search.first_match( );
			const bool                       listed = digits && digits->m_page == -1 &&
			                    digits->m_item == static_cast< std::int32_t >( config.find( "timer_digits" ) ) &&
			                    digits->m_section_index == 0;

			// spaces alone search for nothing; clear ends it.
			const bool blank = run_search( search, pages, "   " ).empty( ) && !search.searching( );
			run_search( search, pages, "hud" );
			search.clear( );
			const bool cleared = !search.searching( ) && *search.result_count( ) == 0;

			return found && listed && blank && cleared;
		}

		// the search over the list's rows and other pages: every word in a label, description, sub-section, name or
		// page label, without case; matches grouped by page and sub-section.
		bool test_settings_search( ) {
			Config config;
			add_settings_fixture( config );
			settings::SettingsModel model( config );
			model.rebuild( );

			// the mods' rows, which the Mods page offers.
			settings::SettingsModel mods( config, true );
			mods.rebuild( );

			settings::search_source_t video{ };
			video.m_entries = &video_entries;
			const settings::search_page_t pages[]{ { "Client", -1, list_source( model ) },
			                                       { "Video", 0, video },
			                                       { "Triggers", 1, {} },
			                                       { "Mods", 2, list_source( mods ) } };

			settings::SettingsSearch search;
			const bool               matched = search_matches_words( search, pages );
			const bool               found   = search_knows_its_matches( search, pages, config );

			// more matches than fit: the first ones, said so.
			settings::search_source_t endless{ };
			endless.m_entries = &endless_entries;
			const settings::search_page_t many[]{ { "Endless", 2, endless } };
			search.run( "same", many, 1 );
			const bool truncated = search.truncated( ) && search.matches( ) == 400 &&
			                       *search.result_count( ) == settings::SettingsSearch::max_results;

			return matched && found && truncated;
		}

		// a key fills the same rows again in place: rows past the results show nothing, only a row that shows
		// something else fades in again, and the same matches change nothing.
		bool test_settings_search_rows( ) {
			settings::search_source_t video{ };
			video.m_entries = &video_entries;
			const settings::search_page_t pages[]{ { "Video", 0, video } };
			settings::SettingsSearch      search;
			const auto turned = [ & ]( std::size_t index ) { return search.results( )[ index ].m_turned; };
			const auto kind   = [ & ]( std::size_t index ) {
                return static_cast< settings::result_kind_t >( search.results( )[ index ].m_kind );
			};

			// "video": the page, Display with two rows, Picture with one.
			search.run( "video", pages, 1 );
			const bool filled = *search.result_count( ) == 6 && search.rows( ) == 6 && search.changed( );
			bool       before[ 6 ]{ };

			for( std::size_t index = 0; index < 6; ++index )
				before[ index ] = turned( index );

			// the same matches: nothing changes.
			search.run( "vid", pages, 1 );
			bool same = !search.changed( ) && *search.result_count( ) == 6;

			for( std::size_t index = 0; index < 6; ++index )
				same = same && turned( index ) == before[ index ];

			// "display": the page, Display and its two rows stay as they
			// were; the rows after them are kept and show nothing.
			search.run( "display", pages, 1 );
			const bool kept   = search.changed( ) && *search.result_count( ) == 4 && search.rows( ) == 6;
			const bool steady = turned( 0 ) == before[ 0 ] && turned( 1 ) == before[ 1 ] &&
			                    turned( 2 ) == before[ 2 ] && turned( 3 ) == before[ 3 ];
			const bool emptied = kind( 4 ) == settings::result_kind_t::none &&
			                     kind( 5 ) == settings::result_kind_t::none && search.results( )[ 5 ].m_index == 5;

			// "brightness": only Brightness under Picture; the second row
			// shows another heading, so it fades in again.
			search.run( "brightness", pages, 1 );
			const bool moved = *search.result_count( ) == 3 && turned( 0 ) == before[ 0 ] &&
			                   turned( 1 ) != before[ 1 ] &&
			                   std::strcmp( search.results( )[ 1 ].m_label, "Picture" ) == 0 &&
			                   kind( 3 ) == settings::result_kind_t::none && search.rows( ) == 6;

			// ending the search keeps the rows, all showing nothing; the
			// next one fills them again and fades every row in.
			search.clear( );
			bool cleared = !search.searching( ) && *search.result_count( ) == 0 && search.rows( ) == 6;

			for( std::size_t index = 0; index < 6; ++index )
				cleared = cleared && kind( index ) == settings::result_kind_t::none;

			search.run( "video", pages, 1 );
			const bool again = search.changed( ) && *search.result_count( ) == 6 &&
			                   kind( 0 ) == settings::result_kind_t::page && search.first_match( ) == search.match( 2 );

			return filled && same && kept && steady && emptied && moved && cleared && again;
		}

		// the screen's row of a setting: 1 on, 0 off, -1 not shown.
		int row_on( settings::SettingsScreen& screen, setting_id_t setting ) {
			const settings::row_t* row = row_of( screen.model( ), setting );
			if( !row )
				return -1;

			return row->m_on ? 1 : 0;
		}

		// a setting changed while Settings is closed isn't worked into the
		// list until something reads it: opening, or a search from a page.
		// while it shows, at once.
		bool test_settings_closed_changes( ) {
			Ui     ui;
			Config config;
			add_settings_fixture( config );
			settings::SettingsScreen screen( config, ui );

			if( !screen.install( ) || !screen.open( ) )
				return false;

			const setting_id_t timer = config.find( "timer_visible" );

			config.set_toggle( timer, false );
			const bool live = row_on( screen, timer ) == 0;

			screen.close( );
			config.set_toggle( timer, true );
			const bool kept   = row_on( screen, timer ) == 0;
			const bool opened = screen.open( ) && row_on( screen, timer ) == 1;

			screen.close( );
			config.set_toggle( timer, false );
			screen.set_query( "timer" );
			const bool searched = row_on( screen, timer ) == 0;

			return live && kept && opened && searched;
		}

		// the result a page was asked to show.
		struct shown_result_t {
			std::int32_t m_section{ -2 };
			std::int32_t m_item{ -2 };
		};

		bool show_result( void* context, std::int32_t section, std::int32_t item ) {
			*static_cast< shown_result_t* >( context ) = { section, item };
			return true;
		}

		// the screen's search: a match on the list opens its section with the row highlighted, one on a page asks the
		// page to show it; Enter opens the first match and Escape clears a search before it leaves.
		bool test_settings_search_screen( ) {
			shown_result_t shown;
			Ui             ui;
			Config         config;
			add_settings_fixture( config );
			settings::SettingsScreen  screen( config, ui );
			settings::search_source_t video{ };
			video.m_entries = &video_entries;
			video.m_show    = show_result;
			video.m_context = &shown;

			if( !screen.install( ) || !screen.add_page( "video", "Video", "game_options_video" ) ||
			    !screen.add_search_source( "video", video ) || screen.add_search_source( "nowhere", video ) ||
			    !screen.open( ) )
				return false;

			const std::int32_t scale = static_cast< std::int32_t >( config.find( "hud_scale" ) );
			screen.set_query( "hud scale" );
			const bool searching = screen.search( ).searching( ) &&
			                       search_outline( screen.search( ) ) == "0:HUD & crosshair|1:HUD|2:HUD scale|";
			const bool opened = !screen.open_result( 0 ) && screen.open_result( 2 ) && !screen.search( ).searching( ) &&
			                    screen.highlight( ) == scale &&
			                    settings_outline( screen.model( ) ) == "0:HUD|2:HUD scale|" &&
			                    screen.model( ).page( ) == 1 && screen.model( ).jump_row( ) == 1;

			// a page's match: its source shows it.
			screen.set_query( "brightness" );
			const bool typed = screen.highlight( ) == -1;
			screen.search_key( ui_key::down );
			const bool waited = screen.search( ).searching( ) && shown.m_item == -2;
			screen.search_key( ui_key::enter );
			const bool paged = shown.m_section == 1 && shown.m_item == 12 && !screen.search( ).searching( );

			// Escape: the search first, then the screen.
			screen.set_query( "timer" );
			screen.key( ui_key::escape );
			const bool cleared = !screen.search( ).searching( ) && ui.showing( settings::SettingsScreen::screen_id );
			screen.key( ui_key::escape );
			const bool left = !ui.showing( settings::SettingsScreen::screen_id );

			// opening the list again starts without a search or a highlight.
			screen.set_query( "hud" );
			screen.open( );
			const bool fresh = !screen.search( ).searching( ) && screen.highlight( ) == -1;

			return searching && opened && typed && waited && paged && cleared && left && fresh;
		}

		// a choice row shows its label; step wraps around, set takes an id,
		// and only offered ids are taken. the dropdown's list is the offered
		// entries, and picking one does what stepping to it does.
		bool test_settings_choice( ) {
			constexpr setting_choice_t choices[]{
			    { "pb", "Personal best" }, { "sum_of_best", "Sum of best" }, { "none", "Nothing" } };
			setting_info_t info{ "timer_compare",
			                     "client",
			                     "Timer",
			                     "Compare against",
			                     "What splits are measured against.",
			                     setting_type_t::choice,
			                     0.0,
			                     0.0,
			                     0.0,
			                     "pb" };
			info.m_choices      = choices;
			info.m_choice_count = 3;

			Config                  config;
			const setting_id_t      compare = config.add( info );
			settings::SettingsModel model( config );
			model.rebuild( );

			const settings::row_t& row   = model.rows( )[ 1 ];
			const bool             shown = row.m_type == static_cast< std::int32_t >( setting_type_t::choice ) &&
			                   std::strcmp( row.m_value, "Personal best" ) == 0 && !row.m_note[ 0 ];
			const bool back = model.step( compare, -1 ) && std::strcmp( config.text( compare ), "none" ) == 0 &&
			                  std::strcmp( row.m_value, "Nothing" ) == 0;
			const bool around = model.step( compare, 1 ) && model.step( compare, 1 ) &&
			                    std::strcmp( config.text( compare ), "sum_of_best" ) == 0 &&
			                    model.current_choice( compare ) == 1;
			const bool picked = model.set_value( compare, "none" ) && !model.set_value( compare, "golds" ) &&
			                    !model.toggle( compare ) && model.reset( compare ) &&
			                    std::strcmp( row.m_value, "Personal best" ) == 0;

			const bool list = model.choice_count( compare ) == 3 &&
			                  std::strcmp( model.choice_label( compare, 1 ), "Sum of best" ) == 0 &&
			                  !model.choice_label( compare, 3 ) && model.choice_count( invalid_setting ) == 0;
			const bool chosen = model.choose( compare, 2 ) && std::strcmp( config.text( compare ), "none" ) == 0 &&
			                    std::strcmp( row.m_value, "Nothing" ) == 0 && !model.choose( compare, 3 );

			return shown && back && around && picked && list && chosen;
		}

		// a made-up page behind a dropdown: rows 0 (twenty entries) and 1
		// (none), with the picks and steps it was sent.
		struct dropdown_page_t {
			std::string m_log;
			Dropdown    m_dropdown;

			// row 0 lists twenty names, the thirteenth current.
			static bool fill( void*, std::int32_t owner, Dropdown& dropdown ) {
				const char* names[]{ "Alpha", "Bravo", "Charlie", "Delta", "Echo",   "Foxtrot", "Golf",
				                     "Hotel", "India", "Juliett", "Kilo",  "Lima",   "Mike",    "November",
				                     "Oscar", "Papa",  "Quebec",  "Romeo", "Sierra", "Tango" };

				if( owner != 0 )
					return false;

				for( std::size_t index = 0; index < 20; ++index )
					dropdown.add( names[ index ], index == 12 );

				return true;
			}

			static void picked( void* context, std::int32_t owner, std::size_t index ) {
				static_cast< dropdown_page_t* >( context )->m_log += "pick " + std::to_string( owner ) + " " +
				                                                     std::to_string( index ) + ";";
			}

			static void stepped( void* context, std::int32_t owner, std::int32_t direction ) {
				static_cast< dropdown_page_t* >( context )->m_log += "step " + std::to_string( owner ) + " " +
				                                                     std::to_string( direction ) + ";";
			}

			dropdown_page_t( ) {
				Dropdown::source_t source{ };
				source.m_fill    = fill;
				source.m_pick    = picked;
				source.m_step    = stepped;
				source.m_context = this;
				m_dropdown.set_source( source );
			}
		};

		// opening the list and moving through it.
		bool dropdown_moves( dropdown_page_t& page ) {
			Dropdown& dropdown = page.m_dropdown;

			// it opens on the current entry, scrolled into view.
			const bool none = !dropdown.open( 1 ) && !dropdown.open( -1 ) && !dropdown.showing( ) &&
			                  *dropdown.item_count( ) == 0;
			const bool opened = dropdown.open( 0 ) && dropdown.owner( ) == 0 && dropdown.count( ) == 20 &&
			                    dropdown.highlighted( ) == 12 && dropdown.first( ) == 8 &&
			                    *dropdown.item_count( ) == Dropdown::shown_items && dropdown.items( )[ 4 ].m_current &&
			                    dropdown.items( )[ 4 ].m_highlighted &&
			                    std::strcmp( dropdown.items( )[ 4 ].m_label, "Mike" ) == 0 &&
			                    dropdown.items( )[ 0 ].m_index == 8;

			// Down past the shown entries scrolls; Home and End go to the ends.
			dropdown.captured( ui_key::down, -1, 0 );
			dropdown.captured( ui_key::down, -1, 0 );
			dropdown.captured( ui_key::down, -1, 0 );
			dropdown.captured( ui_key::down, -1, 0 );
			const bool moved = dropdown.highlighted( ) == 16 && dropdown.first( ) == 9 &&
			                   dropdown.items( )[ 7 ].m_highlighted;
			dropdown.captured( ui_key::end, -1, 0 );
			const bool end = dropdown.highlighted( ) == 19 && dropdown.first( ) == 12;
			dropdown.captured( ui_key::home, -1, 0 );
			dropdown.captured( ui_key::up, -1, 0 );
			const bool home = dropdown.highlighted( ) == 0 && dropdown.first( ) == 0;
			dropdown.captured( ui_key::page_down, -1, 0 );
			const bool paged = dropdown.highlighted( ) == Dropdown::shown_items;

			// a letter jumps to the next entry starting with it, wrapping.
			dropdown.captured( ui_key::a + ( 't' - 'a' ), -1, 0 );
			const bool jumped = dropdown.highlighted( ) == 19;
			dropdown.captured( ui_key::a + ( 'k' - 'a' ), -1, 0 );
			const bool wrapped = dropdown.highlighted( ) == 10 && dropdown.first( ) <= 10 &&
			                     dropdown.first( ) + Dropdown::shown_items > 10;
			dropdown.captured( ui_key::digit_0 + 7, -1, 0 );
			const bool no_match = dropdown.highlighted( ) == 10;

			// the wheel scrolls without moving the highlight; the mouse moves it.
			const std::size_t first = dropdown.first( );
			dropdown.captured( 0, -1, 1 );
			const bool wheel = dropdown.first( ) == first + 1 && dropdown.highlighted( ) == 10;
			dropdown.hover( 11 );
			const bool hovered = dropdown.highlighted( ) == 11 && page.m_log.empty( );

			const bool all = none && opened && moved && end && home && paged && jumped && wrapped && no_match &&
			                 wheel && hovered;
			if( !all )
				std::printf( "\n  none=%d opened=%d moved=%d end=%d home=%d paged=%d jumped=%d wrapped=%d no_match=%d "
				             "wheel=%d hovered=%d\n",
				             none, opened, moved, end, home, paged, jumped, wrapped, no_match, wheel, hovered );

			return all;
		}

		// picking and closing, from the list dropdown_moves left open.
		bool dropdown_picks_and_closes( dropdown_page_t& page ) {
			Dropdown& dropdown = page.m_dropdown;

			// Enter picks the highlighted entry and closes the list, which keeps
			// its entries while it fades out.
			dropdown.captured( ui_key::enter, -1, 0 );
			const bool picked = page.m_log == "pick 0 11;" && !dropdown.showing( ) &&
			                    *dropdown.item_count( ) == Dropdown::shown_items;
			page.m_log.clear( );

			// Escape and a click outside close it with nothing picked; keys
			// reach a closed list no more.
			dropdown.open( 0 );
			dropdown.captured( ui_key::escape, -1, 0 );
			const bool escaped = !dropdown.showing( ) && page.m_log.empty( );
			dropdown.open( 0 );
			dropdown.captured( 0, 0, 0 );
			const bool outside = !dropdown.showing( ) && page.m_log.empty( );
			dropdown.captured( ui_key::enter, -1, 0 );
			dropdown.pick( 3 );
			const bool closed = page.m_log.empty( );

			// Space picks too; a click picks the entry under it.
			dropdown.open( 0 );
			dropdown.captured( ui_key::space, -1, 0 );
			dropdown.open( 0 );
			dropdown.pick( 2 );
			const bool space = page.m_log == "pick 0 12;pick 0 2;";
			page.m_log.clear( );

			// on a closed row Left and Right step; other keys do nothing.
			dropdown.key( 0, ui_key::left );
			dropdown.key( 0, ui_key::right );
			dropdown.key( 0, ui_key::up );
			const bool stepped = page.m_log == "step 0 -1;step 0 1;";

			const bool all = picked && escaped && outside && closed && space && stepped;
			if( !all )
				std::printf( "\n  picked=%d escaped=%d outside=%d closed=%d space=%d stepped=%d\n", picked, escaped,
				             outside, closed, space, stepped );

			return all;
		}

		// the list opens on the current entry; keys move, jump and pick, Escape and a click
		// outside close it, the wheel scrolls, and Left and Right step a closed row.
		bool test_dropdown( ) {
			dropdown_page_t page;

			return dropdown_moves( page ) && dropdown_picks_and_closes( page );
		}

		// the settings screen's choice rows open the dropdown over the model:
		// picking applies the entry as stepping does, Left and Right step.
		bool test_settings_dropdown( ) {
			constexpr setting_choice_t choices[]{
			    { "pb", "Personal best" }, { "sum_of_best", "Sum of best" }, { "none", "Nothing" } };
			setting_info_t info{ "timer_compare",
			                     "client",
			                     "Timer",
			                     "Compare against",
			                     "What splits are measured against.",
			                     setting_type_t::choice,
			                     0.0,
			                     0.0,
			                     0.0,
			                     "pb" };
			info.m_choices      = choices;
			info.m_choice_count = 3;
			setting_info_t toggle{ "timer_show",           "client", "Timer", "Show timer", "Shows the timer.",
			                       setting_type_t::toggle, 1.0,      0.0,     1.0,          "" };

			Ui                       ui;
			Config                   config;
			const setting_id_t       compare = config.add( info );
			const setting_id_t       show    = config.add( toggle );
			settings::SettingsScreen screen( config, ui );

			if( !screen.install( ) )
				return false;

			// only the choice row opens it, on the current value.
			Dropdown&  dropdown = screen.dropdown( );
			const bool listed   = !dropdown.open( static_cast< std::int32_t >( show ) ) &&
			                    dropdown.open( static_cast< std::int32_t >( compare ) ) && dropdown.count( ) == 3 &&
			                    dropdown.highlighted( ) == 0 && std::strcmp( dropdown.label( 2 ), "Nothing" ) == 0;
			// picking applies the entry.
			dropdown.captured( ui_key::down, -1, 0 );
			dropdown.captured( ui_key::enter, -1, 0 );
			const bool picked = std::strcmp( config.text( compare ), "sum_of_best" ) == 0 && !dropdown.showing( );

			// Left steps the closed row.
			dropdown.key( static_cast< std::int32_t >( compare ), ui_key::left );
			const bool stepped = std::strcmp( config.text( compare ), "pb" ) == 0;

			// typing jumps; Escape leaves the value as it was.
			dropdown.open( static_cast< std::int32_t >( compare ) );
			dropdown.captured( ui_key::a + ( 'n' - 'a' ), -1, 0 );
			const bool jumped = dropdown.highlighted( ) == 2;
			dropdown.captured( ui_key::escape, -1, 0 );
			const bool kept = std::strcmp( config.text( compare ), "pb" ) == 0 && !dropdown.showing( );

			// leaving the screen closes an open list.
			dropdown.open( static_cast< std::int32_t >( compare ) );
			screen.close( );

			return listed && picked && stepped && jumped && kept && !dropdown.showing( );
		}

		bool test_colour_hex( ) {
			// every form a player may type, '#' or not, either case, blanks around.
			rgba_t          colour{ };
			colour_format_t format{ };
			bool ok = parse_hex_colour( "#40a0FF", colour, &format ) && colour == rgba_t{ 0x40, 0xA0, 0xFF, 0xFF } &&
			          format == colour_format_t::rgb;
			ok = ok && parse_hex_colour( " 00ff00 ", colour ) && colour == rgba_t{ 0x00, 0xFF, 0x00, 0xFF };
			ok = ok && parse_hex_colour( "#F80", colour, &format ) && colour == rgba_t{ 0xFF, 0x88, 0x00, 0xFF } &&
			     format == colour_format_t::rgb;
			ok = ok && parse_hex_colour( "#F808", colour, &format ) && colour == rgba_t{ 0xFF, 0x88, 0x00, 0x88 } &&
			     format == colour_format_t::rgba;
			ok = ok && parse_hex_colour( "#11223380", colour, &format ) && colour == rgba_t{ 0x11, 0x22, 0x33, 0x80 } &&
			     format == colour_format_t::rgba;

			// anything else changes nothing.
			const rgba_t kept = colour;

			for( const char* wrong : { "", "#", "#12345", "#1234567", "#123456789", "zz0000", "#12 3456", "#ff00gg",
			                           "rgb(1,2,3)", "##ff0000" } )
				ok = ok && !parse_hex_colour( wrong, colour ) && colour == kept;

			// nothing at all, and the format of a setting's default.
			ok = ok && !parse_hex_colour( nullptr, colour ) && hex_format( "#FFFFFF" ) == colour_format_t::rgb &&
			     hex_format( "#FFFFFFFF" ) == colour_format_t::rgba && hex_format( "add" ) == colour_format_t::rgb &&
			     hex_format( "hello" ) == colour_format_t::none;

			// written back upper case, in the format asked for.
			char text[ 12 ]{ };
			format_hex_colour( { 0xAB, 0x0C, 0xFF, 0x7F }, colour_format_t::rgb, text, sizeof( text ) );
			ok = ok && std::strcmp( text, "#AB0CFF" ) == 0;
			format_hex_colour( { 0xAB, 0x0C, 0xFF, 0x7F }, colour_format_t::rgba, text, sizeof( text ) );
			ok = ok && std::strcmp( text, "#AB0CFF7F" ) == 0;
			format_hex_colour( { }, colour_format_t::none, text, sizeof( text ) );
			ok = ok && text[ 0 ] == '\0';

			// every colour reads back as written.
			for( std::uint32_t value = 0; ok && value <= 0xFFFFFFu; value += 0x010307u ) {
				const rgba_t written{ static_cast< std::uint8_t >( value >> 16 ),
				                      static_cast< std::uint8_t >( value >> 8 ), static_cast< std::uint8_t >( value ),
				                      static_cast< std::uint8_t >( value >> 4 ) };
				rgba_t       read{ };
				format_hex_colour( written, colour_format_t::rgba, text, sizeof( text ) );
				ok = parse_hex_colour( text, read ) && read == written;
			}

			return ok;
		}

		bool test_colour_channels( ) {
			// 0 to 255, blanks and leading zeros allowed.
			std::uint8_t value = 7;
			bool ok = parse_channel( "0", value ) && value == 0 && parse_channel( " 255 ", value ) && value == 255 &&
			          parse_channel( "042", value ) && value == 42;

			// anything else leaves the value.
			for( const char* wrong : { "", " ", "256", "-1", "1.5", "0x10", "12a", "1000" } )
				ok = ok && !parse_channel( wrong, value ) && value == 42;

			return ok && !parse_channel( nullptr, value );
		}

		bool hsv_is( const hsv_t& hsv, float h, float s, float v ) {
			return std::fabs( hsv.m_h - h ) < 0.01f && std::fabs( hsv.m_s - s ) < 0.001f &&
			       std::fabs( hsv.m_v - v ) < 0.001f;
		}

		bool test_colour_hsv( ) {
			const auto close_to = []( float left, float right ) { return std::fabs( left - right ) < 0.001f; };

			// the primaries, black and grey.
			bool ok = hsv_is( to_hsv( { 255, 0, 0 } ), 0.0f, 1.0f, 1.0f ) &&
			          hsv_is( to_hsv( { 0, 255, 0 } ), 120.0f, 1.0f, 1.0f ) &&
			          hsv_is( to_hsv( { 0, 0, 255 } ), 240.0f, 1.0f, 1.0f ) &&
			          hsv_is( to_hsv( { 255, 0, 255 } ), 300.0f, 1.0f, 1.0f ) &&
			          hsv_is( to_hsv( { 0, 0, 0 } ), 0.0f, 0.0f, 0.0f ) &&
			          hsv_is( to_hsv( { 128, 128, 128 } ), 0.0f, 0.0f, 128.0f / 255.0f );
			// a colour between them.
			const hsv_t blue = to_hsv( { 0x40, 0xA0, 0xFF } );
			ok               = ok && close_to( blue.m_h, 60.0f * ( ( 64.0f - 160.0f ) / 191.0f + 4.0f ) ) &&
			     close_to( blue.m_s, 191.0f / 255.0f ) && close_to( blue.m_v, 1.0f );
			// back to colours; hue wraps, the rest is clamped.
			ok = ok && from_hsv( { 0.0f, 1.0f, 1.0f } ) == rgba_t{ 255, 0, 0, 255 } &&
			     from_hsv( { 360.0f, 1.0f, 1.0f } ) == rgba_t{ 255, 0, 0, 255 } &&
			     from_hsv( { -120.0f, 1.0f, 1.0f } ) == rgba_t{ 0, 0, 255, 255 } &&
			     from_hsv( { 60.0f, 1.0f, 1.0f }, 9 ) == rgba_t{ 255, 255, 0, 9 } &&
			     from_hsv( { 180.0f, 2.0f, -1.0f } ) == rgba_t{ 0, 0, 0, 255 } &&
			     from_hsv( { 90.0f, 0.0f, 1.0f } ) == rgba_t{ 255, 255, 255, 255 };

			// every colour comes back through its hue, saturation and value.
			for( std::uint32_t value = 0; ok && value <= 0xFFFFFFu; value += 0x010101u * 3u + 0x000100u ) {
				const rgba_t colour{ static_cast< std::uint8_t >( value >> 16 ),
				                     static_cast< std::uint8_t >( value >> 8 ), static_cast< std::uint8_t >( value ),
				                     200 };
				ok = from_hsv( to_hsv( colour ), 200 ) == colour;
			}

			// and a grid over all three channels.
			for( int r = 0; ok && r < 256; r += 5 )
				for( int g = 0; ok && g < 256; g += 3 )
					for( int b = 0; ok && b < 256; b += 7 ) {
						const rgba_t colour{ static_cast< std::uint8_t >( r ), static_cast< std::uint8_t >( g ),
						                     static_cast< std::uint8_t >( b ), 255 };
						ok = from_hsv( to_hsv( colour ) ) == colour;
					}

			return ok;
		}

		// a colour row behind a picker, for its tests.
		struct picker_row_t {
			rgba_t          m_colour{ 0xFF, 0xFF, 0xFF, 0xFF };
			colour_format_t m_format{ colour_format_t::rgb };
			bool            m_alpha{ };
			bool            m_locked{ };
			int             m_applied{ };

			static bool read( void* context, std::int32_t owner, rgba_t& colour, colour_format_t& format,
			                  bool& alpha ) {
				const picker_row_t& row = *static_cast< picker_row_t* >( context );
				colour                  = row.m_colour;
				format                  = row.m_format;
				alpha                   = row.m_alpha;

				return owner == 3 && !row.m_locked;
			}

			static void apply( void* context, std::int32_t, const rgba_t& colour ) {
				picker_row_t& row = *static_cast< picker_row_t* >( context );
				row.m_colour      = colour;
				++row.m_applied;
			}

			ColourPicker::source_t source( ) {
				ColourPicker::source_t out{ };
				out.m_read    = read;
				out.m_apply   = apply;
				out.m_context = this;

				return out;
			}
		};

		// opening, the square and the strips.
		bool picker_drags( ColourPicker& picker, picker_row_t& row ) {
			// opens only on a row that is there.
			const bool opened = !picker.open( 4 ) && picker.open( 3 ) && picker.showing( ) &&
			                    picker.channel_count( ) == 3 && std::strcmp( picker.hex( ), "#FFFFFF" ) == 0 &&
			                    picker.presets( )[ 0 ].m_current;

			// the square and the strips, live; no alpha strip without alpha.
			picker.drag_hue( 2.0f / 3.0f );
			const bool still_white = row.m_colour == rgba_t{ 255, 255, 255, 255 } &&
			                         std::fabs( picker.hsv( ).m_h - 240.0f ) < 0.01f;
			picker.drag_area( 1.0f, 0.0f );
			const bool blue = row.m_colour == rgba_t{ 0, 0, 255, 255 } &&
			                  std::strcmp( picker.hex( ), "#0000FF" ) == 0 &&
			                  std::strcmp( picker.channels( )[ 2 ].m_text, "255" ) == 0;
			picker.drag_alpha( 0.0f );
			const bool no_alpha = row.m_colour.m_a == 255;

			// dragging to black and back keeps the hue: a grey has none.
			picker.drag_area( 1.0f, 1.0f );
			picker.drag_area( 1.0f, 0.0f );
			const bool hue_kept = row.m_colour == rgba_t{ 0, 0, 255, 255 };

			return opened && still_white && blue && no_alpha && hue_kept;
		}

		// typing: a valid colour applies at once and the field keeps its text; text that is no
		// colour applies nothing and is marked; the end of the edit shows the colour again.
		bool picker_takes_typing( ColourPicker& picker, picker_row_t& row ) {
			picker.typed( 0, "ff8800" );
			const bool typed = row.m_colour == rgba_t{ 0xFF, 0x88, 0x00, 0xFF } &&
			                   std::strcmp( picker.hex( ), "ff8800" ) == 0 && !picker.hex_bad( ) &&
			                   std::strcmp( picker.channels( )[ 1 ].m_text, "136" ) == 0;
			const int applied = row.m_applied;
			picker.typed( 0, "ff88" );
			picker.typed( 0, "ff88z" );
			const bool rejected = picker.hex_bad( ) && row.m_applied == applied + 1 &&
			                      row.m_colour == rgba_t{ 0xFF, 0xFF, 0x88, 0xFF } &&
			                      std::strcmp( picker.hex( ), "ff88z" ) == 0;
			picker.done( 0, "" );
			const bool restored = !picker.hex_bad( ) && std::strcmp( picker.hex( ), "#FFFF88" ) == 0;

			// the R, G and B fields, then - and + on them.
			picker.typed( 2, "300" );
			const bool channel_bad = picker.channels( )[ 1 ].m_bad && row.m_colour.m_g == 0xFF;
			picker.typed( 2, "16" );
			const bool channel = !picker.channels( )[ 1 ].m_bad && row.m_colour == rgba_t{ 0xFF, 16, 0x88, 0xFF } &&
			                     std::strcmp( picker.channels( )[ 1 ].m_text, "16" ) == 0 &&
			                     std::strcmp( picker.hex( ), "#FF1088" ) == 0;
			picker.done( 2, "16" );
			picker.step( 0, -1, true );
			picker.step( 1, 1, false );
			const bool stepped = row.m_colour == rgba_t{ 245, 17, 0x88, 0xFF } &&
			                     std::strcmp( picker.channels( )[ 0 ].m_text, "245" ) == 0;

			return typed && rejected && restored && channel_bad && channel && stepped;
		}

		bool picker_presets_and_closing( ColourPicker& picker, picker_row_t& row ) {
			// a preset keeps the alpha; an A field only with alpha.
			picker.pick_preset( 5 );
			const bool preset = row.m_colour == rgba_t{ 0, 255, 0, 255 } && picker.presets( )[ 5 ].m_current &&
			                    !picker.presets( )[ 0 ].m_current;
			picker.typed( 4, "10" );
			const bool no_a = row.m_colour.m_a == 255;

			// a change from elsewhere shows; Escape, Enter or a press outside closes.
			row.m_colour = { 10, 20, 30, 255 };
			picker.refresh( );
			const bool refreshed = std::strcmp( picker.hex( ), "#0A141E" ) == 0;
			picker.captured( ui_key::a, -1 );
			const bool open_on = picker.showing( );
			picker.captured( 0, 0 );
			const bool closed = !picker.showing( );

			return preset && no_a && refreshed && open_on && closed;
		}

		bool picker_with_alpha( ColourPicker& picker, picker_row_t& row ) {
			// with alpha: the A field and strip; a hex without alpha digits keeps it.
			row.m_alpha  = true;
			row.m_format = colour_format_t::rgba;
			picker.toggle( 3 );
			picker.drag_alpha( 0.5f );
			const bool alpha = picker.channel_count( ) == 4 && row.m_colour.m_a == 128 &&
			                   std::strcmp( picker.hex( ), "#0A141E80" ) == 0;
			picker.typed( 0, "#123456" );
			const bool kept_alpha = row.m_colour == rgba_t{ 0x12, 0x34, 0x56, 128 };

			// typing past a short "#RGBA" on the way leaves the alpha as it was.
			picker.done( 0, "" );
			picker.typed( 0, "ff88" );
			picker.typed( 0, "ff8800" );
			const bool passed_short = row.m_colour == rgba_t{ 0xFF, 0x88, 0x00, 128 };
			picker.typed( 0, "#12345640" );
			picker.typed( 4, "255" );
			const bool a_field = row.m_colour.m_a == 255;
			picker.toggle( 3 );
			const bool toggled = !picker.showing( );

			// the row's own field: a colour applies, anything else shows the row's again.
			row.m_applied = 0;
			picker.set_text( 3, "#abc" );
			const bool row_text = row.m_colour == rgba_t{ 0xAA, 0xBB, 0xCC, 255 } && row.m_applied == 1;
			picker.set_text( 3, "nope" );
			const bool row_rejected = row.m_colour == rgba_t{ 0xAA, 0xBB, 0xCC, 255 } && row.m_applied == 2;

			// a locked row opens nothing.
			row.m_locked = true;
			return alpha && kept_alpha && passed_short && a_field && toggled && row_text && row_rejected &&
			       !picker.open( 3 );
		}

		bool test_colour_picker( ) {
			picker_row_t row;
			ColourPicker picker;
			picker.set_source( row.source( ) );

			// each step carries on where the one before left the row.
			return picker_drags( picker, row ) && picker_takes_typing( picker, row ) &&
			       picker_presets_and_closing( picker, row ) && picker_with_alpha( picker, row );
		}

		// the colour rows the settings colour test works on.
		struct colour_settings_t {
			setting_id_t m_colour{ };
			setting_id_t m_opacity{ };
			setting_id_t m_tint{ };
			setting_id_t m_word{ };
			setting_id_t m_blue{ };
		};

		colour_settings_t add_colour_settings( Config& config ) {
			colour_settings_t out{ };
			out.m_colour = config.add( { "crosshair_colour", "client", "Crosshair", "Colour", "The crosshair's colour.",
			                             setting_type_t::text, 0.0, 0.0, 0.0, "#FFFFFF" } );
			out.m_opacity = config.add( { "crosshair_alpha", "client", "Crosshair", "Opacity", "How opaque.",
			                              setting_type_t::integer, 255.0, 0.0, 255.0, nullptr } );
			out.m_tint    = config.add( { "test_tint", "client", "Crosshair", "Tint", "A colour with alpha.",
			                              setting_type_t::text, 0.0, 0.0, 0.0, "#11223344" } );
			out.m_word    = config.add( { "test_word", "client", "Crosshair", "Word", "Text that happens to be hex.",
			                              setting_type_t::text, 0.0, 0.0, 0.0, "add" } );
			out.m_blue    = config.add( { "test_blue", "client", "Crosshair", "Blue", "#RRGGBB, or #RRGGBBAA.",
			                              setting_type_t::text, 0.0, 0.0, 0.0, "#40A0FF" } );

			return out;
		}

		// which rows get a swatch and a picker.
		bool colour_rows_listed( const settings::SettingsModel& model, const colour_settings_t& ids ) {
			const settings::row_t* colour  = row_of( model, ids.m_colour );
			const settings::row_t* tint    = row_of( model, ids.m_tint );
			const settings::row_t* word    = row_of( model, ids.m_word );
			const settings::row_t* opacity = row_of( model, ids.m_opacity );

			return colour && colour->m_colour && std::strcmp( colour->m_swatch, "#FF8000FF" ) == 0 && tint &&
			       tint->m_colour && std::strcmp( tint->m_swatch, "#11223344" ) == 0 && word && !word->m_colour &&
			       opacity && !opacity->m_colour;
		}

		// the picker on a setting with a paired opacity, and the row's own field.
		bool colour_writes_paired( settings::SettingsScreen& screen, Config& config, const colour_settings_t& ids ) {
			const settings::SettingsModel& model  = screen.model( );
			const setting_id_t             colour = ids.m_colour;
			ColourPicker&                  picker = screen.colours( );

			// the picker writes the setting's own format, and the paired opacity.
			const bool opened = picker.open( static_cast< std::int32_t >( colour ) ) && picker.channel_count( ) == 4 &&
			                    std::strcmp( picker.hex( ), "#FF8000" ) == 0;
			picker.drag_alpha( 0.0f );
			picker.typed( 0, "#0f0" );
			const bool written = std::strcmp( config.text( colour ), "#00FF00" ) == 0 &&
			                     config.integer( ids.m_opacity ) == 0 &&
			                     std::strcmp( row_of( model, colour )->m_swatch, "#00FF0000" ) == 0;

			// a change from elsewhere (its Reset) shows in the open picker.
			config.set_integer( ids.m_opacity, 255 );
			screen.model( ).reset( colour );
			const bool reset = std::strcmp( picker.hex( ), "#FFFFFF" ) == 0 && picker.colour( ).m_a == 255;

			// the row's own field: normalised, or shown again.
			picker.set_text( static_cast< std::int32_t >( colour ), " 4080ff " );
			const bool typed = std::strcmp( config.text( colour ), "#4080FF" ) == 0;
			picker.set_text( static_cast< std::int32_t >( colour ), "blue" );
			const bool kept = std::strcmp( config.text( colour ), "#4080FF" ) == 0;

			return opened && written && reset && typed && kept;
		}

		// settings whose own text holds the alpha.
		bool colour_writes_alpha_digits( ColourPicker& picker, Config& config, const colour_settings_t& ids ) {
			const setting_id_t tint = ids.m_tint;
			const setting_id_t blue = ids.m_blue;

			// alpha digits of its own, and no picker for a word.
			const bool tinted = picker.open( static_cast< std::int32_t >( tint ) ) && picker.channel_count( ) == 4 &&
			                    std::strcmp( picker.hex( ), "#11223344" ) == 0;
			picker.drag_area( 0.0f, 0.0f );
			const bool white = std::strcmp( config.text( tint ), "#FFFFFF44" ) == 0;
			const bool words = !picker.open( static_cast< std::int32_t >( ids.m_word ) ) && !picker.showing( );

			// "#RRGGBB" with alpha digits of its own: written only while it isn't solid.
			const bool blue_open = picker.open( static_cast< std::int32_t >( blue ) ) && picker.channel_count( ) == 4 &&
			                       std::strcmp( picker.hex( ), "#40A0FF" ) == 0;
			picker.drag_alpha( 0.5f );
			const bool see_through = std::strlen( config.text( blue ) ) == 9 &&
			                         std::strncmp( config.text( blue ), "#40A0FF", 7 ) == 0 &&
			                         std::strcmp( picker.hex( ), config.text( blue ) ) == 0;

			// solid again, the digits go.
			picker.drag_alpha( 1.0f );
			const bool solid = std::strcmp( config.text( blue ), "#40A0FF" ) == 0;

			return tinted && white && words && blue_open && see_through && solid;
		}

		bool test_settings_colour( ) {
			Ui                       ui;
			Config                   config;
			const colour_settings_t  ids    = add_colour_settings( config );
			const setting_id_t       colour = ids.m_colour;
			settings::SettingsScreen screen( config, ui );

			if( !config.set_text( colour, "#ff8000" ) || !screen.install( ) ||
			    !screen.set_colour_alpha( "crosshair_colour", "crosshair_alpha" ) ||
			    !screen.set_colour_alpha( "test_blue", nullptr ) )
				return false;

			// the section's rows.
			screen.select_section( "Crosshair" );
			const bool rows = colour_rows_listed( screen.model( ), ids );

			// what the picker and the fields write.
			ColourPicker& picker = screen.colours( );
			const bool    paired = colour_writes_paired( screen, config, ids );
			const bool    own    = colour_writes_alpha_digits( picker, config, ids );

			// leaving Settings closes it.
			picker.open( static_cast< std::int32_t >( colour ) );
			screen.close( );

			return rows && paired && own && !picker.showing( );
		}

		bool test_settings_edits( ) {
			Config config;
			add_settings_fixture( config );
			settings::SettingsModel model( config );
			model.rebuild( );

			const setting_id_t visible = config.find( "timer_visible" );
			const setting_id_t digits  = config.find( "timer_digits" );
			const setting_id_t scale   = config.find( "hud_scale" );
			const setting_id_t name    = config.find( "demo_name" );
			const setting_id_t restart = config.find( "zeta_restart" );

			const bool values = model.toggle( visible ) && !config.toggle( visible ) &&
			                    model.set_value( digits, "2" ) && config.integer( digits ) == 2 &&
			                    model.set_value( digits, "1.4" ) && config.integer( digits ) == 1 &&
			                    model.set_value( digits, "9" ) && config.integer( digits ) == 3 &&
			                    !model.set_value( digits, "x" ) && config.integer( digits ) == 3 &&
			                    model.set_value( scale, "1.25" ) &&
			                    std::fabs( config.decimal( scale ) - 1.25f ) < 1e-6f && model.set_value( name, "pb" ) &&
			                    std::strcmp( config.text( name ), "pb" ) == 0 && !model.toggle( digits ) &&
			                    model.reset( digits ) && config.integer( digits ) == 3;

			// the bind editor: escape cancels, an unbindable code keeps
			// waiting, a real key binds and ends the capture, clear unbinds.
			const bool started = model.begin_capture( restart ) && model.capturing( ) && !model.begin_capture( digits );
			const bool escaped = !model.capture_key( settings::key_escape ) && !model.capturing( ) &&
			                     config.key( restart ) == 29;
			model.begin_capture( restart );
			const bool waiting = !model.capture_key( 200 ) && model.capturing( );
			const bool bound   = model.capture_key( 92 ) && !model.capturing( ) && config.key( restart ) == 92;
			const bool cleared = model.clear_key( restart ) && config.key( restart ) == settings::key_none;

			return values && started && escaped && waiting && bound && cleared;
		}

		// a number field: typing only edits its text; Enter, or leaving after an edit, commits it, clamped into range.
		// text that isn't a number changes nothing.
		bool test_settings_typed_numbers( ) {
			bool       edited{ };
			const bool typing = !commit_now( field_event_t::typed, edited ) && edited &&
			                    !commit_now( field_event_t::typed, edited ) && edited;
			const bool enter = commit_now( field_event_t::enter, edited ) && !edited &&
			                   !commit_now( field_event_t::left, edited ) && !edited;
			const bool left = !commit_now( field_event_t::typed, edited ) &&
			                  commit_now( field_event_t::left, edited ) && !edited &&
			                  !commit_now( field_event_t::left, edited );

			Config config;
			add_settings_fixture( config );
			config.add( { "tiny", "client", "Timer", "Tiny", "A small range.", setting_type_t::decimal, 0.05, 0.0, 0.1,
			              nullptr } );
			settings::SettingsModel model( config );
			model.rebuild( );

			const setting_id_t digits = config.find( "timer_digits" );
			const setting_id_t scale  = config.find( "hud_scale" );
			const setting_id_t tiny   = config.find( "tiny" );
			const auto same    = []( float value, float expected ) { return std::fabs( value - expected ) < 1e-6f; };
			const bool partial = !model.set_value( scale, "-" ) && !model.set_value( scale, "" ) &&
			                     !model.set_value( scale, "." ) && same( config.decimal( scale ), 1.0f );
			const bool decimal = model.set_value( scale, "1." ) && same( config.decimal( scale ), 1.0f ) &&
			                     model.set_value( scale, "0.75" ) && same( config.decimal( scale ), 0.75f ) &&
			                     model.set_value( scale, "-0.5" ) && same( config.decimal( scale ), 0.5f ) &&
			                     model.set_value( scale, "99" ) && same( config.decimal( scale ), 2.0f ) &&
			                     model.set_value( tiny, "5" ) && config.decimal( tiny ) <= 0.1f &&
			                     config.decimal( tiny ) > 0.0999f && model.set_value( tiny, "-0.5" ) &&
			                     !std::signbit( config.decimal( tiny ) ) && model.set_value( tiny, "-0" ) &&
			                     !std::signbit( config.decimal( tiny ) ) && config.decimal( tiny ) == 0.0f;
			const bool whole = model.set_value( digits, "-3" ) && config.integer( digits ) == 0 &&
			                   model.set_value( digits, "2.6" ) && config.integer( digits ) == 3;

			model.select_page( 1 );
			const settings::row_t* row = settings_row( model, "HUD scale" );

			return typing && enter && left && partial && decimal && whole && row &&
			       std::strcmp( row->m_value, "2" ) == 0;
		}

		// what a HUD element shows and where belongs to the layout editor: its older settings are state now, so no
		// section or search lists them; the HUD's other settings stay.
		bool test_settings_placement_rows( ) {
			Config           config;
			Ui               ui;
			hud::HudRegistry registry;
			registry.install( ui, &config );
			registry.add( { "timer", "screens/hud/timer.rml", "Timer", 0.025f, 0.044f, true } );
			config.add( { "hud_example", "client", "HUD", "Example HUD row", "Another HUD setting.",
			              setting_type_t::toggle, 0.0, 0.0, 0.0, nullptr } );
			settings::SettingsModel model( config );
			model.rebuild( );
			std::size_t hud = 0;
			while( hud < *model.section_count( ) && std::strcmp( model.sections( )[ hud ].m_label, "HUD" ) != 0 )
				++hud;

			const bool shown = model.select( hud ) && settings_row( model, "Example HUD row" ) &&
			                   !settings_row( model, "Timer" ) && !settings_row( model, "Timer (Challenge mode)" ) &&
			                   !settings_row( model, "Timer_anchor" ) && !settings_row( model, "Timer_x" );
			const settings::search_page_t pages[]{ { "Client", -1, list_source( model ) } };
			settings::SettingsSearch      search;
			search.run( "timer", pages, 1 );
			const bool searched = *search.result_count( ) == 0 && config.find( "hud.cm.timer" ) != invalid_setting &&
			                      config.find( "hud_timer_anchor" ) != invalid_setting;

			return shown && searched;
		}

		// a mod's entry and heading show its manifest name, from its switch
		// on the Mods page; a mod without one shows its id.
		bool test_settings_mod_names( ) {
			Config config;
			add_settings_fixture( config );
			config.add( { "mods.zeta", "client", "Mods", "Zeta Tools", "Loads this mod when the client starts.",
			              setting_type_t::toggle, 1.0, 0.0, 0.0, nullptr } );
			settings::SettingsModel model( config, true );

			const bool listed  = model.show_page( "mods" ) && sections_outline( model ) == "0:alpha|1:Zeta Tools|";
			const bool heading = settings_outline( model ).find( "0:Zeta Tools|1:Display|2:Show zeta|" ) !=
			                     std::string::npos;
			const settings::search_page_t pages[]{ { "Mods", 0, list_source( model ) } };
			settings::SettingsSearch      search;
			search.run( "zeta", pages, 1 );
			const bool searched = search_outline( search ).rfind( "0:Mods|1:Zeta Tools|2:Show zeta|", 0 ) == 0;

			return listed && heading && searched;
		}

		// settings are the same in every game mode: the screen offers no
		// profile selector and marks no row as per profile.
		bool test_settings_no_profiles( ) {
			const std::string document = read_text( fixture_path( "../src/ui/screens/settings/settings.rml" ) );
			return document.find( "settings-list" ) != std::string::npos &&
			       document.find( "profile" ) == std::string::npos && document.find( "Fullgame" ) == std::string::npos;
		}

		// each click action gets its kind of sound, and the first in
		// precedence plays when several were asked for.
		bool test_ui_sound_picks( ) {
			const bool picks = click_sound( "back()", false, false ) == ui_sound_t::back &&
			                   click_sound( "action('close')", false, false ) == ui_sound_t::back &&
			                   click_sound( "cancel_reset()", false, false ) == ui_sound_t::back &&
			                   click_sound( "leave()", false, false ) == ui_sound_t::back &&
			                   click_sound( "step(row.id, 1)", false, false ) == ui_sound_t::step &&
			                   click_sound( "map_step(-1)", false, false ) == ui_sound_t::step &&
			                   click_sound( "speed(1)", false, false ) == ui_sound_t::step &&
			                   click_sound( "select(3)", false, false ) == ui_sound_t::click &&
			                   click_sound( "backup()", false, false ) == ui_sound_t::click &&
			                   click_sound( nullptr, false, false ) == ui_sound_t::click &&
			                   click_sound( "option_step(option.index, 1)", true, false ) == ui_sound_t::toggle_on &&
			                   click_sound( "toggle(row.id)", true, true ) == ui_sound_t::toggle_off;
			bool files = true;

			for( std::size_t index = 0; index < ui_sound_count; ++index ) {
				const std::string file = ui_sound_file( static_cast< ui_sound_t >( index ) );
				files                  = files && file.rfind( "ui/", 0 ) == 0 && file.size( ) > 7 &&
				        file.compare( file.size( ) - 4, 4, ".wav" ) == 0 &&
				        ui_sound_name( static_cast< ui_sound_t >( index ) )[ 0 ] != '\0';
			}

			ui_sound_t first{ };
			const bool order = !first_sound( 0, first ) &&
			                   first_sound( ( 1u << static_cast< int >( ui_sound_t::hover ) ) |
			                                    ( 1u << static_cast< int >( ui_sound_t::click ) ),
			                                first ) &&
			                   first == ui_sound_t::click;

			return picks && files && order;
		}

		// the sounds a UiSounds asked its player for.
		struct played_sounds_t {
			std::size_t m_count{ };
			ui_sound_t  m_sound{ };
			float       m_volume{ };

			static void play( void* context, ui_sound_t sound, const char*, float volume ) {
				played_sounds_t& played = *static_cast< played_sounds_t* >( context );
				++played.m_count;
				played.m_sound  = sound;
				played.m_volume = volume;
			}

			// does the pending request play this one sound?
			bool plays( UiSounds& sounds, ui_sound_t sound ) {
				const std::size_t before = m_count;
				sounds.play_pending( );

				return m_count == before + 1 && m_sound == sound;
			}

			bool silent( UiSounds& sounds ) {
				const std::size_t before = m_count;
				sounds.play_pending( );

				return m_count == before;
			}
		};

		// a volume past the end is clamped; volume 0 and off are silent.
		bool sound_volume_and_off( UiSounds& sounds, played_sounds_t& played ) {
			// louder than full plays at full.
			sounds.set_volume( 2.0f );
			sounds.request( ui_sound_t::back, 7.0 );
			const bool clamped = played.plays( sounds, ui_sound_t::back ) && played.m_volume == 1.0f;

			// nothing at volume 0.
			sounds.set_volume( 0.0f );
			sounds.request( ui_sound_t::back, 8.0 );
			const bool muted = played.silent( sounds );

			// nothing while off.
			sounds.set_volume( 0.5f );
			sounds.set_enabled( false );
			sounds.request( ui_sound_t::error, 9.0 );
			const bool off = played.silent( sounds );

			// on again, at the volume set.
			sounds.set_enabled( true );
			sounds.request( ui_sound_t::success, 10.0 );
			const bool on = played.plays( sounds, ui_sound_t::success ) && played.m_volume == 0.5f;

			return clamped && muted && off && on;
		}

		// hovers are spaced out, a screen's sound needs a press just before and no other sound, one sound plays
		// a frame, and off or at volume 0 nothing plays.
		bool test_ui_sound_requests( ) {
			played_sounds_t played;
			UiSounds        sounds;
			sounds.set_player( played_sounds_t::play, &played );

			// hovers close together play once.
			sounds.request( ui_sound_t::hover, 1.0 );
			const bool hover = played.plays( sounds, ui_sound_t::hover );
			sounds.request( ui_sound_t::hover, 1.05 );
			const bool hover_spaced = played.silent( sounds );
			sounds.request( ui_sound_t::hover, 1.2 );
			const bool hover_again = played.plays( sounds, ui_sound_t::hover );

			// opening needs a press just before.
			sounds.request( ui_sound_t::open, 2.0 );
			const bool open_unpressed = played.silent( sounds );
			sounds.note_press( 3.0 );
			sounds.request( ui_sound_t::open, 3.1 );
			const bool open_pressed = played.plays( sounds, ui_sound_t::open );
			// a close right after a click stays silent.
			sounds.note_press( 4.0 );
			sounds.request( ui_sound_t::click, 4.0 );
			const bool click = played.plays( sounds, ui_sound_t::click );
			sounds.request( ui_sound_t::close, 4.1 );
			const bool close_after_click = played.silent( sounds );

			// two requests in one frame play one sound.
			sounds.request( ui_sound_t::hover, 6.0 );
			sounds.request( ui_sound_t::toggle_on, 6.0 );
			const bool one_a_frame = played.plays( sounds, ui_sound_t::toggle_on ) && played.silent( sounds );

			return hover && hover_spaced && hover_again && open_unpressed && open_pressed && click &&
			       close_after_click && one_a_frame && sound_volume_and_off( sounds, played );
		}

		// Settings > Audio's two rows are client settings the Settings
		// list leaves to the Audio page, served and set by their command names.
		bool test_menu_sound_settings( ) {
			Config               config;
			UiSounds             sounds;
			settings::MenuSounds menu_sounds;

			// installed, both rows start at their defaults.

			if( !menu_sounds.install( config, sounds ) )
				return false;

			float      value{ };
			const bool defaults = sounds.enabled( ) && sounds.volume( ) == settings::MenuSounds::default_volume &&
			                      menu_sounds.value( settings::MenuSounds::enabled_command, value ) && value == 1.0f;

			// set by command name; the volume is clamped, bad input refused.
			const bool off = menu_sounds.set( settings::MenuSounds::enabled_command, "0" ) && !sounds.enabled( ) &&
			                 menu_sounds.value( settings::MenuSounds::enabled_command, value ) && value == 0.0f;
			const bool volume = menu_sounds.set( settings::MenuSounds::volume_command, "1.5" ) &&
			                    sounds.volume( ) == 1.0f &&
			                    menu_sounds.set( settings::MenuSounds::volume_command, "0.25" ) &&
			                    menu_sounds.value( settings::MenuSounds::volume_command, value ) && value == 0.25f;
			const bool refused = !menu_sounds.set( settings::MenuSounds::volume_command, "loud" ) &&
			                     !menu_sounds.set( "volume", "1" ) && !menu_sounds.value( "volume", value );

			// the Settings list leaves the row to the Audio page, and it goes with removal.
			const setting_info_t* info     = config.info( config.find( settings::MenuSounds::enabled_setting ) );
			const bool            unlisted = info && !settings::SettingsModel::listed( *info );
			menu_sounds.remove( );
			const bool removed = !menu_sounds.value( settings::MenuSounds::enabled_command, value );

			return defaults && off && volume && refused && unlisted && removed;
		}

		// Settings > About shows the client's version and folder, joins
		// the navigation once even when installed again, and its document
		// binds both.
		bool test_settings_about( ) {
			Ui                       ui;
			Config                   config;
			settings::SettingsScreen screen( config, ui );
			settings::AboutPage      about;

			if( !screen.install( ) || !about.install( ui, screen, version( ), "C:/Programs/P2SR Client" ) )
				return false;

			// the page shows both, and is added once.
			const bool shown = std::strcmp( about.version( ), ( std::string{ "Version " } + version( ) ).c_str( ) ) ==
			                       0 &&
			                   std::strcmp( about.folder( ), "C:/Programs/P2SR Client" ) == 0;
			const bool page = screen.page_count( ) == 1 && std::strcmp( screen.pages( )[ 0 ].m_id, "about" ) == 0 &&
			                  std::strcmp( screen.pages( )[ 0 ].m_label, "About" ) == 0;
			const bool again = about.install( ui, screen, version( ), "" ) && screen.page_count( ) == 1;
			about.remove( );

			// its document binds them.
			const std::string document = read_text( fixture_path( "../src/ui/screens/settings/about.rml" ) );
			const bool        bound    = document.find( "data-model=\"about\"" ) != std::string::npos &&
			                   document.find( "{{ version }}" ) != std::string::npos &&
			                   document.find( "{{ folder }}" ) != std::string::npos;

			return shown && page && again && bound;
		}

		// picking a sub-section jumps there, and Page Up and Down walk over the pages' ends.
		bool subsection_jumps_and_turns( Ui& ui, settings::SettingsScreen& screen, ui_model_t video, ui_model_t mods ) {
			// each page is one scrolling list: picking a sub-section jumps there smoothly, a row kept in view; the
			// scroll's own sub-section moves only the highlight; a page that opens is there at once.
			const settings::page_jump_t start = screen.page_jump( video );
			screen.set_subsection( video, 1, 7 );
			const settings::page_jump_t to = screen.page_jump( video );
			const bool jumps = start.m_instant && to.m_serial == start.m_serial + 1 && to.m_section == 1 &&
			                   to.m_row == 7 && !to.m_instant && screen.subsection( video ) == 1;
			screen.spy_subsection( video, 2 );
			const bool spied = screen.subsection( video ) == 2 && screen.page_jump( video ).m_serial == to.m_serial;

			// Page Up and Page Down past a page's ends: the page before at
			// its last sub-section (the list's last page before the first
			// page), the one after at its first; nothing past the last.
			const bool counted = screen.set_page_sections( "video", 3 ) && !screen.set_page_sections( "none", 1 );
			const bool back    = screen.turn_from( "audio", -1 ) && ui.showing( "sample_video" ) &&
			                  !ui.showing( "sample_mods" ) && screen.subsection( video ) == 2 &&
			                  screen.page_jump( video ).m_section == 2 && screen.page_jump( video ).m_instant;
			const bool on = screen.turn_from( "video", 1 ) && ui.showing( "sample_mods" ) &&
			                screen.subsection( mods ) == 0 && !screen.turn_from( "none", 1 ) &&
			                !screen.turn_from( "video", -1 );
			const bool list = screen.turn_from( "audio", 1 ) && ui.showing( settings::SettingsScreen::screen_id ) &&
			                  std::strcmp( screen.model( ).pages( )[ screen.model( ).page( ) ].m_id, "hud" ) == 0 &&
			                  screen.model( ).selected( ) == 0;
			const bool walked = jumps && spied && counted && back && on && list;

			if( !walked )
				std::printf( "\n  jumps=%d spied=%d counted=%d back=%d on=%d list=%d\n", jumps, spied, counted, back,
				             on, list );

			return walked;
		}

		// each page's document lists its sub-sections under its own entry
		// (Mods lists its mods there, all of them in one list).
		bool documents_list_subsections( ) {
			bool listed = true;

			for( const char* path :
			     { "../src/ui/screens/game_options/game_options.rml", "../src/ui/screens/triggers/triggers.rml",
			       "../src/ui/screens/modpacks/modpacks.rml" } ) {
				const std::string document = read_text( fixture_path( path ) );
				listed                     = listed && document.find( "nav-sections" ) != std::string::npos &&
				         document.find( "subsection" ) != std::string::npos &&
				         document.find( "<scroll-spy" ) != std::string::npos &&
				         document.find( "spy-section" ) != std::string::npos;
			}

			return listed;
		}

		// every page under the navigation highlights one sub-section, kept by its own model, as the
		// list does; a model given back frees its slot.
		bool test_settings_subsections( ) {
			Ui                       ui;
			Config                   config;
			settings::SettingsScreen screen( config, ui );
			add_settings_fixture( config );

			// two pages that share the navigation.
			const ui_model_t video = ui.create_model( "sample_video" );
			const ui_model_t mods  = ui.create_model( "sample_mods" );
			if( !screen.install( ) || !screen.bind_navigation( video ) || !screen.bind_navigation( mods ) ||
			    !screen.add_page( "video", "Video", "sample_video" ) ||
			    !screen.add_page( "audio", "Audio", "sample_mods" ) )
				return false;

			// every page starts at the first one.
			const bool first = screen.subsection( video ) == 0 && screen.subsection( mods ) == 0;

			// each page keeps the one picked for it.
			screen.set_subsection( video, 2 );
			screen.set_subsection( mods, -1 );
			const bool picked = screen.subsection( video ) == 2 && screen.subsection( mods ) == 0;

			// opening a page starts it at the one asked for.
			const bool opened = screen.show( 1, 3 ) && screen.subsection( mods ) == 3 && screen.show( 0 ) &&
			                    screen.subsection( video ) == 0 && !screen.show( 2, 1 );
			const bool walked = subsection_jumps_and_turns( ui, screen, video, mods );

			// an unbound model frees its slot for another.
			screen.unbind_navigation( video );
			const ui_model_t other = ui.create_model( "sample_other" );
			const bool       freed = screen.subsection( video ) == -1 && screen.bind_navigation( other ) &&
			                   screen.subsection( other ) == 0 && screen.subsection( mods ) == 0;

			const bool listed = documents_list_subsections( );

			ui.destroy_model( video );
			ui.destroy_model( mods );
			ui.destroy_model( other );

			if( !( first && picked && opened && walked && freed && listed ) )
				std::printf( "\n  first=%d picked=%d opened=%d walked=%d freed=%d listed=%d\n", first, picked, opened,
				             walked, freed, listed );

			return first && picked && opened && walked && freed && listed;
		}

		// - and + move a number by its step and stop at the range's ends.
		bool test_settings_steps( ) {
			Config config;
			add_settings_fixture( config );
			settings::SettingsModel model( config );
			model.rebuild( );

			// whole numbers step by one and stop at the end.
			const setting_id_t digits = config.find( "timer_digits" );
			const setting_id_t scale  = config.find( "hud_scale" );
			const bool whole = model.step( digits, -1 ) && config.integer( digits ) == 2 && model.step( digits, 1 ) &&
			                   model.step( digits, 1 ) && config.integer( digits ) == 3;

			// 0.5 to 2 steps automatically, never more than crosses it in
			// 30 presses: 0.05s.
			model.select_page( 1 );

			const bool decimal = model.step( scale, 1 ) && std::fabs( config.decimal( scale ) - 1.05f ) < 1e-6f &&
			                     model.step( scale, -1 ) && model.step( scale, -1 ) &&
			                     std::fabs( config.decimal( scale ) - 0.95f ) < 1e-6f;

			for( int press = 0; press < 40; ++press )
				model.step( scale, -1 );

			return whole && decimal && std::fabs( config.decimal( scale ) - 0.5f ) < 1e-6f &&
			       !model.step( config.find( "demo_name" ), 1 );
		}

		bool shown( void ( *format )( std::int64_t, char*, std::size_t ), std::int64_t value, const char* expected ) {
			char text[ 32 ]{ };
			format( value, text, sizeof( text ) );

			return std::strcmp( text, expected ) == 0;
		}

		// ui_sandbox --record's fixed clock is the one the UI reads (fades,
		// toasts, RmlUi's animations); null goes back to the steady clock.
		double g_fixed_seconds{ };

		bool test_ui_clock( ) {
			set_ui_clock( []( ) noexcept { return g_fixed_seconds; } );
			// the fixed clock is read as it stands, and follows it.
			g_fixed_seconds = 12.5;
			bool ok         = ui_clock( ) == 12.5;
			g_fixed_seconds = 12.5 + 1.0 / 60.0;
			ok              = ok && ui_clock( ) == 12.5 + 1.0 / 60.0;

			// back on the steady clock, time moves forward.
			set_ui_clock( nullptr );
			const double first = ui_clock( );

			return ok && first != g_fixed_seconds && ui_clock( ) >= first;
		}

		// p2sr_test_pointer's steps: parsed from words, then played on
		// the UI's clock one after another, each from where the last ended.
		bool parse_pointer( std::vector< std::string > words, std::vector< test_pointer_step_t >& steps ) {
			std::string error;
			return parse_test_pointer( words, steps, error );
		}

		// the words become steps; bad words add none.
		bool test_pointer_parses( std::vector< test_pointer_step_t >& steps ) {
			bool ok = parse_pointer( { "glide", "100", "200", "500" }, steps ) && parse_pointer( { "click" }, steps ) &&
			          parse_pointer( { "type", "Landing", "zone" }, steps ) &&
			          parse_pointer( { "key", "a", "ctrl" }, steps ) &&
			          parse_pointer( { "glide", "@trigger_editor", "select(rule.index)#2" }, steps );
			ok = ok && steps.size( ) == 7 && steps[ 0 ].m_seconds == 0.5 &&
			     steps[ 1 ].m_kind == test_pointer_step_t::kind_t::press &&
			     steps[ 3 ].m_kind == test_pointer_step_t::kind_t::release && steps[ 4 ].m_text == "Landing zone" &&
			     steps[ 5 ].m_key == os::key_t::a && steps[ 5 ].m_modifiers == os::modifier_control &&
			     steps[ 6 ].m_screen == "trigger_editor" && steps[ 6 ].m_text == "select(rule.index)" &&
			     steps[ 6 ].m_nth == 1;
			std::vector< test_pointer_step_t > refused;
			ok = ok && !parse_pointer( { "glide", "1" }, refused ) && !parse_pointer( { "press", "thumb" }, refused ) &&
			     !parse_pointer( { "fly" }, refused ) && !parse_pointer( { "wait", "-5" }, refused ) &&
			     refused.empty( );

			return ok;
		}

		// the screen an element is on finds it at 7, nth.
		bool find_pointer_target( void*, const std::string& screen, const std::string&, std::size_t nth, float& x,
		                          float& y ) {
			x = 7.0f;
			y = static_cast< float >( nth );

			return screen == "trigger_editor";
		}

		bool test_test_pointer( ) {
			std::vector< test_pointer_step_t > steps;

			if( !test_pointer_parses( steps ) )
				return false;

			// glide 0.5 s to 100,200 from 0,0, then a click and the text.
			TestPointer pointer;

			for( std::size_t index = 0; index < 5; ++index )
				pointer.add( steps[ index ] );

			std::vector< os::input_event_t > events;
			pointer.advance( 10.0, events );
			bool ok = events.size( ) == 1 && events[ 0 ].m_kind == os::input_kind_t::mouse_move &&
			          events[ 0 ].m_x == 0 && pointer.shown( );
			events.clear( );
			pointer.advance( 10.25, events );
			ok = ok && events.size( ) == 1 && events[ 0 ].m_x == 50 && events[ 0 ].m_y == 100;

			// the glide ends at 10.5: the move there and the press in the same frame.
			events.clear( );
			pointer.advance( 10.55, events );
			ok = ok && events.size( ) == 2 && events[ 0 ].m_x == 100 &&
			     events[ 1 ].m_kind == os::input_kind_t::mouse_down && events[ 1 ].m_x == 100 &&
			     events[ 1 ].m_y == 200 && pointer.down( );

			// the release 0.1 s after the press, then the first character at once.
			events.clear( );
			pointer.advance( 10.61, events );
			ok = ok && events.size( ) == 2 && events[ 0 ].m_kind == os::input_kind_t::mouse_up &&
			     events[ 1 ].m_kind == os::input_kind_t::text && events[ 1 ].m_character == 'L' && !pointer.down( );
			events.clear( );
			pointer.advance( 20.0, events );
			ok = ok && events.size( ) == 11 && events.back( ).m_character == 'e' && pointer.idle( );

			// an element target the resolver finds, and one it doesn't.
			pointer.add( steps[ 6 ] );
			events.clear( );
			pointer.advance( 30.0, events, find_pointer_target );
			ok = ok && events.size( ) == 1 && events[ 0 ].m_x == 7 && events[ 0 ].m_y == 1 && pointer.misses( ) == 0;

			// without a resolver the target is a miss, and the pointer stays.
			pointer.add( steps[ 6 ] );
			pointer.advance( 31.0, events );

			return ok && pointer.misses( ) == 1 && pointer.x( ) == 7.0f;
		}

		// p2sr_test_record: the 1/fps steps of wall time, and the QOI encoding.
		bool test_frame_recorder( ) {
			// a 3x2 BGRX image, 4 bytes of row padding: (10,20,30) twice, then
			// (11,20,29) (a small step from the last), then a row of it repeated.
			const std::uint8_t          pixels[]{ 30, 20, 10, 0, 30, 20, 10, 0, 29, 20, 11, 0, 9, 9, 9, 9,
			                                      29, 20, 11, 0, 29, 20, 11, 0, 29, 20, 11, 0, 9, 9, 9, 9 };
			std::vector< std::uint8_t > image;
			encode_qoi( pixels, 3, 2, 16, image );
			const std::vector< std::uint8_t > expected{
			    'q',  'o', 'i', 'f', 0, 0,    0,  3,  0,
			    0,    0,   2,   3,   0, 0xfe, 10, 20, 30,  // a whole pixel: too far from black
			    0xc0,                                      // the same again: a run of 1
			    0x79,                                      // a small step: +1, 0, -1
			    0xc2,                                      // three more the same, to the end: a run of 3
			    0,    0,   0,   0,   0, 0,    0,  1 };

			// a recording starts once, and needs a frame rate.
			FrameRecorder recorder;
			const bool    idle = !recorder.busy( ) && recorder.start( "x", 60.0, 0.0 ) && recorder.busy( ) &&
			                  !recorder.start( "y", 60.0, 0.0 ) && !FrameRecorder( ).start( "z", 0.0, 0.0 );

			// one step for each 1/fps of wall time that passed.
			return idle && image == expected && record_step( -1.0, 60.0 ) == 0 && record_step( 0.0, 60.0 ) == 0 &&
			       record_step( 1.0 / 60.0 - 1e-6, 60.0 ) == 0 && record_step( 1.0 / 60.0 + 1e-6, 60.0 ) == 1 &&
			       record_step( 2.5, 60.0 ) == 150;
		}

		bool same_text( const char* text, const char* expected ) {
			return std::strcmp( text, expected ) == 0;
		}

		// chamber numbers, times and gaps.
		bool display_times( ) {
			char text[ 32 ]{ };
			display::format_chamber_number( 1, text, sizeof( text ) );
			bool ok = same_text( text, "01" );
			display::format_chamber_number( 12, text, sizeof( text ) );
			ok = ok && same_text( text, "12" );
			display::format_time( 565, text, sizeof( text ) );
			ok = ok && same_text( text, "9.41" );
			display::format_time( 5708, text, sizeof( text ) );
			ok = ok && same_text( text, "1:35.13" );
			display::format_time( no_time, text, sizeof( text ) );
			ok = ok && same_text( text, display::missing_text ) && same_text( text, "\xE2\x80\x94" );
			bool behind{ };
			ok = ok && display::format_gap( 565, 530, text, sizeof( text ), behind ) && same_text( text, "+0.58" ) &&
			     behind;
			ok = ok && display::format_gap( 530, 565, text, sizeof( text ), behind ) && same_text( text, "-0.58" ) &&
			     !behind;
			ok = ok && display::format_gap( 565, 565, text, sizeof( text ), behind ) && same_text( text, "0.00" ) &&
			     !behind;
			ok = ok && !display::format_gap( 565, no_time, text, sizeof( text ), behind ) &&
			     same_text( text, "\xE2\x80\x94" ) && !behind;
			return ok;
		}

		// ranks, counts and dates.
		bool display_ranks_and_dates( ) {
			char text[ 32 ]{ };
			display::format_rank( 12, text, sizeof( text ) );
			bool ok = same_text( text, "#12" );
			display::format_rank( 0, text, sizeof( text ) );
			ok = ok && same_text( text, "\xE2\x80\x94" );
			display::format_count( 7, 12, text, sizeof( text ) );
			ok = ok && same_text( text, "7 / 12" );
			display::format_date( 1795960800 + 59 * 60 + 59, text, sizeof( text ) );
			ok = ok && same_text( text, "2026-11-29 14:59" );
			display::format_date( 0, text, sizeof( text ) );
			ok = ok && same_text( text, "1970-01-01 00:00" );

			// local time: the same format, moved by the zone's offset (at most 14 h).
			const std::int64_t offset = os::local_offset_seconds( 1795960800 );
			char               utc[ 32 ]{ };
			display::format_date( 1795960800 + offset, utc, sizeof( utc ) );
			display::format_local_date( 1795960800, text, sizeof( text ) );
			ok = ok && same_text( text, utc ) && offset >= -14 * 3600 && offset <= 14 * 3600;
			return ok;
		}

		// file sizes and the session line.
		bool display_sizes( ) {
			char text[ 32 ]{ };
			display::format_size( 1500, text, sizeof( text ) );
			bool ok = same_text( text, "2 KB" );
			display::format_size( 2516582, text, sizeof( text ) );
			ok = ok && same_text( text, "2.4 MB" );
			display::format_size( 1181116006LL, text, sizeof( text ) );
			ok = ok && same_text( text, "1.1 GB" );
			display::format_size( -1, text, sizeof( text ) );
			ok = ok && same_text( text, "Missing" );

			// the HUD's session line counts the same way.
			attempts::attempt_counts_t counts{ };
			counts.m_attempts = 12;
			counts.m_finished = 7;
			hud::format_finished( counts, text, sizeof( text ) );
			ok = ok && same_text( text, "7 / 12 \xC2\xB7 58%" );

			return ok;
		}

		// how long ago, and how long.
		bool display_spans( ) {
			return shown( display::format_ago, 30, "just now" ) && shown( display::format_ago, 150, "2 min ago" ) &&
			       shown( display::format_ago, 3 * 3600 + 5, "3 h ago" ) &&
			       shown( display::format_ago, 90000, "yesterday" ) &&
			       shown( display::format_ago, 5 * 86400, "5 days ago" ) &&
			       shown( display::format_duration, 45, "45 s" ) && shown( display::format_duration, 720, "12 min" ) &&
			       shown( display::format_duration, 4320, "1 h 12 min" ) &&
			       shown( display::format_duration, -5, "0 s" );
		}

		// the shared formatters every screen writes its values with (docs/style.md, UI).
		bool test_display_formats( ) {
			return display_times( ) && display_ranks_and_dates( ) && display_sizes( ) && display_spans( );
		}

		// a store in a temp folder with a few attempts, read back after the
		// worker wrote them.
		struct menu_store_t {
			TempFolder m_folder{ "menu" };
			Store      m_store;

			~menu_store_t( ) {
				m_store.close( );
			}

			void record( const char* map, attempt_result_t result, std::int32_t ticks, std::int64_t at ) {
				attempt_t attempt{ };
				copy_text( attempt.m_map, map );
				std::snprintf( attempt.m_category, sizeof( attempt.m_category ), "cm" );
				attempt.m_result     = result;
				attempt.m_ticks      = ticks;
				attempt.m_started_at = at;
				m_store.record_attempt( attempt, nullptr, 0 );
			}

			bool fill( ) {
				if( !m_store.open( m_folder.path( ) ) )
					return false;

				record( "sp_a1_intro4", attempt_result_t::finished, 640, 1000 );
				record( "sp_a1_intro4", attempt_result_t::finished, 637, 1100 );
				record( "sp_a1_intro2", attempt_result_t::reset, 300, 1200 );
				record( "sp_a1_intro2", attempt_result_t::finished, 572, 1300 );
				record( "sp_a1_intro2", attempt_result_t::finished, 565, 1400 );
				m_store.close( );

				return m_store.open( m_folder.path( ) );
			}
		};

		// no chamber to continue, or one without a WR: dashes.
		bool menu_view_without_times( Store& store ) {
			menu::menu_view_t view{ };

			// nothing to continue, and no WR yet.
			menu::build_view( store, "", 0, no_time, view );
			const bool empty = !view.m_has_continue && std::strcmp( view.m_gap, "\xE2\x80\x94" ) == 0 &&
			                   view.m_recent_count == 2;
			// a chamber, but still no WR.
			menu::build_view( store, "sp_a1_intro2", 0, no_time, view );
			const bool unknown = std::strcmp( view.m_world_record, "\xE2\x80\x94" ) == 0 &&
			                     std::strcmp( view.m_gap, "\xE2\x80\x94" ) == 0;

			return empty && unknown;
		}

		bool menu_view_with_board_times( Store& store ) {
			menu::menu_view_t view{ };

			// the player's board PBs: Portal Carousel's 9.00 (540
			// ticks) beats the local 9.41 and is the card's PB and gap;
			// Portal Gun has only a board time.
			const board_pb_t pbs[]{ { "sp_a1_intro2", 540, 1700000000 }, { "sp_a1_intro3", 400, 1700000000 } };
			store.set_board_pbs( "cm", pbs, 2 );
			menu::build_view( store, "sp_a1_intro2", 1400 + 125, 530, view );
			const bool board = std::strcmp( view.m_pb, "9.00" ) == 0 && std::strcmp( view.m_gap, "+0.17" ) == 0 &&
			                   view.m_gap_behind && view.m_attempts == 3;

			// a chamber with only a board time.
			menu::build_view( store, "sp_a1_intro3", 0, no_time, view );
			const bool board_only = view.m_has_continue && std::strcmp( view.m_pb, "6.66" ) == 0 &&
			                        view.m_attempts == 0;

			// Portal Carousel's local PBs are slower than its board time,
			// so Recent PBs leaves them out; Smooth Jazz's newest stays.
			const bool beaten = view.m_recent_count == 1 &&
			                    std::strcmp( view.m_recent[ 0 ].m_name, "Smooth Jazz" ) == 0;

			// a board time slower than the local PB: the local PB shows, its
			// gain measured against the better of the board time and the PB before.
			const board_pb_t slower[]{ { "sp_a1_intro2", 566, 1700000000 } };
			store.set_board_pbs( "cm", slower, 1 );
			menu::build_view( store, "sp_a1_intro2", 1400 + 125, 530, view );
			const bool local = std::strcmp( view.m_pb, "9.41" ) == 0 && view.m_recent_count == 2 &&
			                   std::strcmp( view.m_recent[ 0 ].m_time, "9.41" ) == 0 &&
			                   std::strcmp( view.m_recent[ 0 ].m_delta, "-0.02" ) == 0;

			return board && board_only && beaten && local;
		}

		bool test_menu_view( ) {
			menu_store_t store;

			if( !store.fill( ) )
				return false;

			// Portal Carousel: PB 9.41 over 3 attempts, against a WR of 8.83 (530 ticks).
			menu::menu_view_t view{ };
			menu::build_view( store.m_store, "sp_a1_intro2", 1400 + 125, 530, view );
			const bool card = view.m_has_continue && std::strcmp( view.m_continue_name, "Portal Carousel" ) == 0 &&
			                  std::strcmp( view.m_continue_detail,
			                               "Challenge mode \xC2\xB7 Chapter 1 \xC2\xB7 last attempt 2 min ago" ) == 0 &&
			                  std::strcmp( view.m_pb, "9.41" ) == 0 &&
			                  std::strcmp( view.m_world_record, "8.83" ) == 0 &&
			                  std::strcmp( view.m_gap, "+0.58" ) == 0 && view.m_gap_behind && view.m_attempts == 3;

			// recent PBs, newest first, with what each one improved and when:
			// one row per chamber, its newest PB.
			const bool recent = view.m_recent_count == 2 &&
			                    std::strcmp( view.m_recent[ 0 ].m_name, "Portal Carousel" ) == 0 &&
			                    std::strcmp( view.m_recent[ 0 ].m_time, "9.41" ) == 0 &&
			                    std::strcmp( view.m_recent[ 0 ].m_delta, "-0.12" ) == 0 &&
			                    std::strcmp( view.m_recent[ 0 ].m_map, "sp_a1_intro2" ) == 0 &&
			                    std::strcmp( view.m_recent[ 0 ].m_number, "02" ) == 0 &&
			                    std::strcmp( view.m_recent[ 0 ].m_ago, "1 min ago" ) == 0 &&
			                    view.m_recent[ 1 ].m_index == 1 &&
			                    std::strcmp( view.m_recent[ 1 ].m_name, "Smooth Jazz" ) == 0 &&
			                    std::strcmp( view.m_recent[ 1 ].m_delta, "-0.05" ) == 0;
			if( !recent )
				std::printf( "  recent: %zu, %s / %s\n", view.m_recent_count, view.m_recent[ 0 ].m_ago,
				             view.m_recent[ 1 ].m_name );

			return card && recent && menu_view_without_times( store.m_store ) &&
			       menu_view_with_board_times( store.m_store );
		}

		// what the menu asked the client to do.
		struct menu_actions_log_t {
			std::string m_log;
			run_mode_t  m_mode{ run_mode_t::run };
			Events*     m_events{ };

			static void log_text( void* context, const std::string& text ) {
				static_cast< menu_actions_log_t* >( context )->m_log += text;
			}

			static bool resume( void* context, const char* map ) {
				log_text( context, std::string( "resume:" ) + map + " " );
				return true;
			}

			// only settings has a screen to open.
			static bool open( void* context, const char* screen ) {
				log_text( context, std::string( "open:" ) + screen + " " );
				return std::strcmp( screen, "settings" ) == 0;
			}

			static void set_mode( void* context, run_mode_t mode ) {
				menu_actions_log_t& log = *static_cast< menu_actions_log_t* >( context );
				log.m_log += mode == run_mode_t::practice ? "mode:practice " : "mode:run ";

				// tell the menu, as the client would.
				const run_mode_t before = log.m_mode;
				log.m_mode              = mode;
				log.m_events->dispatch( mode_changed_event_t{ mode, before } );
			}

			static void quit( void* context ) {
				log_text( context, "quit " );
			}

			menu::menu_actions_t actions( ) {
				menu::menu_actions_t out{ };
				out.m_context  = this;
				out.m_resume   = resume;
				out.m_open     = open;
				out.m_set_mode = set_mode;
				out.m_quit     = quit;

				return out;
			}
		};

		// the menu comes and goes with the game's own, and its pictures with it.
		bool menu_shows_at_game_menu( Ui& ui, Config& config, Events& events, menu::MenuScreen& screen ) {
			// a CM map loads, then the game returns to its menu: the menu shows
			// and offers that chamber; a map that isn't CM isn't remembered.
			events.dispatch( map_loaded_event_t{ "sp_a1_intro2" } );
			events.dispatch( map_loaded_event_t{ "sp_a2_bts6" } );

			// back at the game's menu.
			game_state_t state{ };
			events.dispatch( frame_event_t{ 1, 0.0f, &state } );
			const bool shown = screen.showing( ) && ui.showing( menu::MenuScreen::screen_id ) &&
			                   screen.view( ).m_has_continue &&
			                   std::strcmp( screen.view( ).m_continue_name, "Portal Carousel" ) == 0;

			// the pictures behind it start at the Continue chamber and drift.
			const ChamberBackdrop& backdrop = screen.backdrop( );
			const bool pictures = std::strcmp( backdrop.map( ), "sp_a1_intro2" ) == 0 && backdrop.cycling( ) &&
			                      backdrop.motion( backdrop.front( ) ) != 0;
			// in a map the menu and its pictures stop.
			std::snprintf( state.m_map, sizeof( state.m_map ), "sp_a1_intro2" );
			events.dispatch( frame_event_t{ 2, 0.0f, &state } );
			const bool hidden = !screen.showing( ) && !ui.showing( menu::MenuScreen::screen_id ) &&
			                    !backdrop.cycling( ) && backdrop.motion( 0 ) == 0 && backdrop.motion( 1 ) == 0;

			// with the cycling setting off the menu comes back to one still picture.
			const setting_id_t cycle = config.find( menu::MenuScreen::cycle_pictures_setting );
			config.set_toggle( cycle, false );
			state.m_map[ 0 ] = '\0';
			events.dispatch( frame_event_t{ 3, 0.0f, &state } );
			const bool still = cycle != invalid_setting && screen.showing( ) && !backdrop.cycling( ) &&
			                   backdrop.motion( backdrop.front( ) ) == 0 &&
			                   std::strcmp( backdrop.map( ), "sp_a1_intro2" ) == 0;

			return shown && pictures && hidden && still;
		}

		// the keys walk the entries and the Continue card, and run them.
		bool menu_keys_navigate( menu::MenuScreen& screen ) {
			// Up stops at the top, Down walks to Quit and stops, Right and Left
			// reach the Continue card and come back.
			screen.key( 91 );
			const bool top = screen.focus( ) == menu::entry_t::challenge_mode;

			for( int press = 0; press < 8; ++press )
				screen.key( 93 );

			const bool bottom = screen.focus( ) == menu::entry_t::quit;
			screen.key( 92 );
			const bool card = screen.focus( ) == menu::entry_t::resume;
			screen.key( 93 );
			const bool stays = screen.focus( ) == menu::entry_t::resume;
			screen.key( 72 );  // Enter on the card resumes
			// Left goes back to the entries.
			screen.key( 90 );
			const bool back = screen.focus( ) == menu::entry_t::challenge_mode;
			// open two screens and switch the mode there and back.
			screen.key( 72 );   // Challenge Mode: not there yet
			screen.key( 107 );  // F1: settings
			screen.key( 70 );   // Tab: practice
			const bool practice = screen.mode( ) == run_mode_t::practice;
			screen.key( 70 );

			return top && bottom && card && stays && back && practice;
		}

		bool menu_quit_asks_first( menu::MenuScreen& screen, const menu_actions_log_t& log ) {
			// Quit asks first: Escape or another entry drops the
			// question, a second press quits.
			screen.activate( menu::entry_t::quit );
			const bool asked = screen.confirming_quit( ) && log.m_log.find( "quit" ) == std::string::npos;
			screen.key( 81 );
			const bool dropped = !screen.confirming_quit( );
			screen.activate( menu::entry_t::quit );
			screen.key( 91 );
			const bool moved = !screen.confirming_quit( ) && log.m_log.find( "quit" ) == std::string::npos;
			// a second press quits.
			screen.activate( menu::entry_t::quit );
			screen.activate( menu::entry_t::quit );

			return asked && dropped && moved;
		}

		// keyboard navigation, actions, the mode switch, remembering the last
		// chamber and showing at the game's menu, without a device.
		bool test_menu_screen( ) {
			menu_store_t store;

			if( !store.fill( ) )
				return false;

			Ui                 ui;
			Config             config;
			Events             events;
			menu_actions_log_t log;
			log.m_events = &events;
			menu::MenuScreen            screen;
			menu::MenuScreen::sources_t sources{ };
			sources.m_ui      = &ui;
			sources.m_store   = &store.m_store;
			sources.m_config  = &config;
			sources.m_events  = &events;
			sources.m_actions = log.actions( );

			if( !screen.install( sources ) ||
			    config.find( menu::MenuScreen::last_chamber_setting ) == invalid_setting ||
			    screen.view( ).m_has_continue )
				return false;

			// the steps, in the order a player would take them.
			const bool shown  = menu_shows_at_game_menu( ui, config, events, screen );
			const bool walked = menu_keys_navigate( screen );
			const bool asked  = menu_quit_asks_first( screen, log );

			// every action reached the client once, in order.
			const std::string expected =
			    "resume:sp_a1_intro2 open:challenge_mode open:settings mode:practice mode:run quit ";
			if( log.m_log != expected )
				std::printf( "  got: %s\n", log.m_log.c_str( ) );

			screen.remove( );

			return shown && walked && asked && log.m_log == expected && screen.mode( ) == run_mode_t::run &&
			       events.listener_count( event_t::frame ) == 0;
		}

		// what the import offer's buttons asked for.
		struct import_answers_t {
			std::string m_log;

			menu::import_offer_t offer( ) {
				menu::import_offer_t out;
				out.m_sar        = true;
				out.m_context    = this;
				out.m_import_sar = []( void* context ) {
					static_cast< import_answers_t* >( context )->m_log += "sar ";
				};

				out.m_import_livesplit = []( void* context ) {
					static_cast< import_answers_t* >( context )->m_log += "livesplit ";
				};

				return out;
			}
		};

		// after answering: a fresh config is offered SAR, and remembers the answer.
		bool import_offer_dismissed( menu::MenuScreen& screen, menu::MenuScreen::sources_t& sources,
		                             import_answers_t& answers ) {
			const menu::import_offer_t offer = answers.offer( );

			// a fresh config: SAR is offered; Escape is Not now and imports nothing.
			Config fresh;
			sources.m_config = &fresh;

			if( !screen.install( sources ) )
				return false;

			const bool with_sar = screen.offer_imports( offer ) &&
			                      std::strstr( screen.offer_text( ), "SAR" ) != nullptr;
			screen.key( 81 );
			const bool dismissed = !screen.offering( ) && answers.m_log == "livesplit ";

			// an answer after that does nothing.
			screen.answer_offer( menu::offer_answer_t::sar );
			const bool late = answers.m_log == "livesplit ";
			screen.remove( );

			// the next start remembers it (a later install, the same config).
			if( !screen.install( sources ) )
				return false;

			const bool remembered = screen.import_offered( ) && !screen.offer_imports( offer );
			screen.remove( );

			return with_sar && dismissed && late && remembered;
		}

		bool test_menu_import_offer( ) {
			Ui                         ui;
			Config                     config;
			Events                     events;
			import_answers_t           answers;
			const menu::import_offer_t offer = answers.offer( );

			// a menu on a config that was never offered anything.
			menu::MenuScreen            screen;
			menu::MenuScreen::sources_t sources{ };
			sources.m_ui     = &ui;
			sources.m_config = &config;
			sources.m_events = &events;

			if( !screen.install( sources ) || screen.import_offered( ) || screen.offering( ) )
				return false;

			// nothing to offer: no card, and the next start asks again.
			const bool nothing = !screen.offer_imports( { true, nullptr, nullptr, &answers } ) && !screen.offering( ) &&
			                     !screen.import_offered( );

			// no SAR setup found: only LiveSplit.
			menu::import_offer_t without = offer;
			without.m_sar                = false;
			const bool livesplit_only    = screen.offer_imports( without ) && screen.offering( ) &&
			                            screen.import_offered( ) &&
			                            std::strstr( screen.offer_text( ), "SAR" ) == nullptr;

			// once: it isn't offered again, even with a SAR setup.
			const bool once = !screen.offer_imports( offer );
			screen.answer_offer( menu::offer_answer_t::livesplit );
			const bool answered = !screen.offering( ) && answers.m_log == "livesplit ";
			screen.remove( );

			return nothing && livesplit_only && once && answered && import_offer_dismissed( screen, sources, answers );
		}

		bool test_render_states( ) {
			for( int state = 0; state <= static_cast< int >( render_state_t::hook_failed ); ++state ) {
				const char* text = render_state_text( static_cast< render_state_t >( state ) );
				if( !text || !text[ 0 ] )
					return false;
			}

			RenderHook hook;

			return hook.state( ) == render_state_t::off && hook.problem( ) == nullptr &&
			       !hook.install( nullptr, nullptr ) && !hook.installed( );
		}

		// p2boost's display adjustment tests.
		bool test_monitor_gamma_curve( ) {
			// 2.2 is a zero-cost identity; lower values brighten and upper values darken.
			const float neutral = monitor_gamma_curve( 2.2f );
			const float bright  = monitor_gamma_curve( 1.6f );
			const float dark    = monitor_gamma_curve( 2.6f );

			return std::fabs( neutral - 1.0f ) < 0.0001f && bright < neutral && dark > neutral;
		}

		bool test_r_intensity_clamp( ) {
			// r_intensity is clamped to Quake Live's 0.0..2.0 range and 1.0 is neutral.
			DisplayAdjustments adjustments;
			adjustments.set_intensity( 1.25f );

			if( std::fabs( adjustments.intensity( ) - 1.25f ) > 0.0001f )
				return false;

			adjustments.set_intensity( 3.0f );

			if( std::fabs( adjustments.intensity( ) - max_intensity ) > 0.0001f )
				return false;

			adjustments.set_intensity( -1.0f );

			if( std::fabs( adjustments.intensity( ) - min_intensity ) > 0.0001f )
				return false;

			// without the console or a device nothing installs, and nothing crashes.
			portal2_modules_t modules{ };
			return !adjustments.install( nullptr ) && !adjustments.installed( ) &&
			       !adjustments.attach( nullptr, modules ) && !adjustments.available( ) &&
			       adjustments.gamma_passes( ) == 0;
		}

		bool test_final_pass_display_mode( ) {
			final_pass_t pass{ };

			// every value neutral: no pass in any mode, so nothing runs.
			if( final_pass( true, 2.2f, 1.0f, pass ) || final_pass( false, 2.2f, 1.0f, pass ) )
				return false;

			// Brightness in a window (borderless too: both are a windowed swap
			// chain) is our curve.
			if( !final_pass( true, 1.8f, 1.0f, pass ) ||
			    std::fabs( pass.m_curve - monitor_gamma_curve( 1.8f ) ) > 0.0001f || pass.m_intensity != 1.0f )
				return false;

			// in exclusive fullscreen DXVK applies the game's own ramp: no pass,
			// or the picture would get it twice.
			if( final_pass( false, 1.8f, 1.0f, pass ) )
				return false;

			// r_intensity is the client's alone, so it still runs there, on a
			// neutral curve.
			if( !final_pass( false, 1.8f, 1.5f, pass ) || pass.m_curve != 1.0f ||
			    std::fabs( pass.m_intensity - 1.5f ) > 0.0001f )
				return false;

			// switching back to a window picks the curve up again.
			return final_pass( true, 1.8f, 1.5f, pass ) &&
			       std::fabs( pass.m_curve - monitor_gamma_curve( 1.8f ) ) < 0.0001f;
		}

		bool present_path_fullscreen( D3DPRESENT_PARAMETERS& parameters ) {
			// fullscreen with mat_vsync 1 and no triple buffering.
			parameters.BackBufferWidth            = 1280;
			parameters.BackBufferHeight           = 720;
			parameters.BackBufferCount            = 1;
			parameters.Windowed                   = FALSE;
			parameters.FullScreen_RefreshRateInHz = 360;
			parameters.PresentationInterval       = D3DPRESENT_INTERVAL_ONE;

			// every field is read from the parameters.
			const present_path_t path = present_path_of( parameters );
			if( !path.m_known || path.m_windowed || path.m_width != 1280 || path.m_height != 720 ||
			    path.m_refresh != 360 || path.m_sync != 1 || dxvk_frame_queue( path ) != 2 )
				return false;

			// the word the render hook publishes gives every field back.
			const present_path_t round = unpack_present_path( pack_present_path( path ) );
			if( !round.m_known || round.m_windowed || round.m_width != 1280 || round.m_height != 720 ||
			    round.m_refresh != 360 || round.m_sync != 1 || round.m_back_buffers != 1 )
				return false;

			// and it reads as one sentence.
			char text[ 160 ]{ };
			describe_present_path( path, false, text, sizeof( text ) );

			if( std::strcmp( text, "fullscreen 1280x720 at 360 Hz, vsync on, up to 2 frames queued in DXVK" ) != 0 )
				return false;

			return true;
		}

		// parameters is the fullscreen set above, changed step by step.
		bool present_path_changes( D3DPRESENT_PARAMETERS& parameters ) {
			// triple buffering lets DXVK queue its default 3; immediate is vsync off.
			parameters.BackBufferCount      = 2;
			parameters.PresentationInterval = D3DPRESENT_INTERVAL_IMMEDIATE;

			present_path_t path = present_path_of( parameters );
			if( path.m_sync != 0 || dxvk_frame_queue( path ) != 3 )
				return false;

			// a window: no refresh rate, and the game never asks for vsync there;
			// DEFAULT is one refresh, and 0 back buffers mean 1.
			parameters.Windowed                   = TRUE;
			parameters.BackBufferCount            = 0;
			parameters.FullScreen_RefreshRateInHz = 0;
			parameters.PresentationInterval       = D3DPRESENT_INTERVAL_DEFAULT;

			path = present_path_of( parameters );
			if( !path.m_windowed || path.m_refresh != 0 || path.m_sync != 1 || dxvk_frame_queue( path ) != 2 )
				return false;

			// the same window without vsync, in words.
			char text[ 160 ]{ };
			parameters.PresentationInterval = D3DPRESENT_INTERVAL_IMMEDIATE;
			describe_present_path( present_path_of( parameters ), true, text, sizeof( text ) );

			if( std::strcmp( text, "borderless window 1280x720, no vsync asked (a window never asks for it), up to 2 "
			                       "frames queued in DXVK" ) != 0 )
				return false;

			return true;
		}

		bool presented_mode_texts( ) {
			char text[ 160 ]{ };

			// what the layer presented: FIFO for mat_vsync in a window,
			// or why it can't be.
			describe_presented_mode( 2, true, true, text, sizeof( text ) );

			if( std::strcmp( text, "presented in FIFO (mat_vsync in a window, through the client's Vulkan layer)" ) !=
			    0 )
				return false;

			describe_presented_mode( 0, true, false, text, sizeof( text ) );

			if( std::strncmp( text, "presented in IMMEDIATE (mat_vsync can't apply", 45 ) != 0 )
				return false;

			describe_presented_mode( 0, false, true, text, sizeof( text ) );

			if( std::strcmp( text, "presented in IMMEDIATE" ) != 0 )
				return false;

			describe_presented_mode( -1, false, false, text, sizeof( text ) );

			if( std::strncmp( text, "no present seen", 15 ) != 0 )
				return false;

			// nothing seen yet.
			describe_present_path( present_path_t{ }, false, text, sizeof( text ) );

			return std::strncmp( text, "not known yet", 13 ) == 0 && unpack_present_path( 0 ).m_known == false;
		}

		bool test_present_path( ) {
			D3DPRESENT_PARAMETERS parameters{ };

			return present_path_fullscreen( parameters ) && present_path_changes( parameters ) &&
			       presented_mode_texts( );
		}

		bool test_viewport_scale_rects( ) {
			D3DSURFACE_DESC target{ };
			target.Format = D3DFMT_A8R8G8B8;
			target.Width  = 2560;
			target.Height = 1440;
			viewport_scale_t result{ };

			// Portal 2 keeps player one's origin at zero and scales its slot size.
			const D3DVIEWPORT9 player_one{ 0, 0, 640, 720, 0.0f, 1.0f };
			if( !scaled_viewport_rect( player_one, target, 0.5f, result ) || result.m_source.left != 0 ||
			    result.m_source.right != 640 || result.m_destination.left != 0 || result.m_destination.right != 1280 ||
			    result.m_destination.bottom != 1440 )
				return false;

			// Player two retains the native half-screen origin instead of moving into
			// a globally scaled coordinate space.
			const D3DVIEWPORT9 player_two{ 1280, 0, 640, 720, 0.0f, 1.0f };
			if( !scaled_viewport_rect( player_two, target, 0.5f, result ) || result.m_source.left != 1280 ||
			    result.m_source.right != 1920 || result.m_destination.left != 1280 ||
			    result.m_destination.right != 2560 )
				return false;

			// Full-screen views use the same calculation and still fill the target.
			const D3DVIEWPORT9 full_view{ 0, 0, 1280, 720, 0.0f, 1.0f };
			if( !scaled_viewport_rect( full_view, target, 0.5f, result ) || result.m_destination.right != 2560 ||
			    result.m_destination.bottom != 1440 )
				return false;

			// a non-even scale leaves the lround destination a pixel short of the
			// target edge; it must snap to the exact edge so no stale strip shows.
			const D3DVIEWPORT9 odd_view{ 0, 0, 844, 475, 0.0f, 1.0f };
			if( !scaled_viewport_rect( odd_view, target, 0.33f, result ) || result.m_destination.right != 2560 ||
			    result.m_destination.bottom != 1440 )
				return false;

			// Tiny engine borders and rectangles that would leave the render target
			// must never be mistaken for scaled gameplay views, and 100% scales nothing.
			const D3DVIEWPORT9 border{ 0, 0, 1, 1440, 0.0f, 1.0f };
			const D3DVIEWPORT9 outside{ 1920, 0, 640, 720, 0.0f, 1.0f };

			return !scaled_viewport_rect( border, target, 0.5f, result ) &&
			       !scaled_viewport_rect( outside, target, 0.5f, result ) &&
			       !scaled_viewport_rect( full_view, target, 1.0f, result );
		}

		bool test_degenerate_viewport_clamp( ) {
			// ss_force_primary_fullscreen's hidden slot scales to 0x0; D3D9 would keep the previous fullscreen
			// viewport and paint the hidden scene over the screen. The clamp keeps one pixel and leaves real
			// viewports alone.
			const D3DVIEWPORT9 hidden_corner{ 2560, 1440, 0, 0, 0.0f, 1.0f };
			const auto         clamped = clamp_degenerate_viewport( hidden_corner );
			if( clamped.Width != 1 || clamped.Height != 1 || clamped.X != 2560 || clamped.Y != 1440 )
				return false;

			const D3DVIEWPORT9 missing_width{ 2560, 1440, 0, 720, 0.0f, 1.0f };
			if( clamp_degenerate_viewport( missing_width ).Width != 1 )
				return false;

			const D3DVIEWPORT9 missing_height{ 2560, 1440, 640, 0, 0.0f, 1.0f };
			if( clamp_degenerate_viewport( missing_height ).Height != 1 )
				return false;

			const D3DVIEWPORT9 real_split{ 0, 0, 640, 720, 0.0f, 1.0f };
			const auto         unchanged = clamp_degenerate_viewport( real_split );

			return unchanged.Width == 640 && unchanged.Height == 720 && unchanged.X == 0 && unchanged.Y == 0;
		}

		// one OS's recorded CommitSetViewports bytes against the running
		// OS's signature: true when it matches at the start and the patch
		// NOPs exactly the two je at width and height.
		bool viewport_commit_matches( const std::uint8_t* code, std::size_t size, std::size_t width,
		                              std::size_t height ) {
			const char*   text  = game::portal2_platform_signatures( ).viewport_commit_skip;
			const Address match = pattern::find( Address( code ), size, pattern::parse( text ) );
			if( !match || match.as< const std::uint8_t* >( ) != code )
				return false;

			std::vector< std::uint8_t > expected;
			std::vector< std::uint8_t > patched;

			if( !viewport_commit_patch( code, text, expected, patched ) || expected.size( ) != height + 2 ||
			    std::memcmp( expected.data( ), code, expected.size( ) ) != 0 )
				return false;

			for( std::size_t i = 0; i < patched.size( ); ++i ) {
				const bool branch = i == width || i == width + 1 || i == height || i == height + 1;
				if( patched[ i ] != ( branch ? 0x90 : code[ i ] ) )
					return false;
			}

			return code[ width ] == 0x74 && code[ height ] == 0x74;
		}

		bool test_viewport_commit_signature( ) {
			// shaderapivk.dll at 0x100127b7: cmp [esi+8],0; je; cmp [esi+0xc],0; je;
			// then the device's SetViewport (slot 47).
			constexpr std::uint8_t windows_commit[]{ 0x83, 0x7e, 0x08, 0x00, 0x74, 0x33, 0x83, 0x7e, 0x0c,
			                                         0x00, 0x74, 0x2d, 0xa1, 0xd8, 0xa5, 0x0d, 0x10, 0x8b,
			                                         0x08, 0x8b, 0x91, 0xbc, 0x00, 0x00, 0x00 };

			// shaderapivk.so at 0x37ba7: mov edx,[ebx+8]; test edx,edx; je;
			// mov eax,[ebx+0xc]; test eax,eax; je; then the same call.
			constexpr std::uint8_t linux_commit[]{ 0x8b, 0x53, 0x08, 0x85, 0xd2, 0x74, 0x3e, 0x8b, 0x43, 0x0c, 0x85,
			                                       0xc0, 0x74, 0x37, 0xa1, 0xf8, 0xaf, 0x11, 0x00, 0x83, 0xec, 0x08,
			                                       0x8b, 0x10, 0x53, 0x50, 0xff, 0x92, 0xbc, 0x00, 0x00, 0x00 };
			const bool on_windows = viewport_commit_matches( windows_commit, sizeof( windows_commit ), 4, 10 );
			const bool on_linux   = viewport_commit_matches( linux_commit, sizeof( linux_commit ), 5, 12 );

			// a signature with one branch, or three, gives no patch.
			std::vector< std::uint8_t > expected;
			std::vector< std::uint8_t > patched;
			const bool refused = !viewport_commit_patch( windows_commit, "83 7E 08 00 74 ?? 83 7E 0C 00", expected,
			                                             patched ) &&
			                     !viewport_commit_patch( windows_commit, "74 ?? 74 ?? 74 ??", expected, patched ) &&
			                     !viewport_commit_patch( windows_commit, nullptr, expected, patched );

			return on_windows != on_linux && refused;
		}

		bool test_viewport_scale_gate( ) {
			// the commit patch, the zero-size clamp and the scaled-view path take
			// effect only below 1; at 1 (the default) and within float noise of it
			// the game's viewports pass through untouched.
			return !viewport_scale_active( 1.0f ) && !viewport_scale_active( 0.9995f ) &&
			       !viewport_scale_active( 2.0f ) && viewport_scale_active( 0.99f ) && viewport_scale_active( 0.5f ) &&
			       viewport_scale_active( 1.0f / 640.0f );
		}

		constexpr test_t tests[]{
		    { "ui tga uncompressed", test_tga_uncompressed },
		    { "ui tga rle", test_tga_rle },
		    { "ui tga rejects", test_tga_rejects },
		    { "ui png encode", test_png_encode },
		    { "ui toast stack", test_toast_stack },
		    { "ui jpeg quadrants", test_jpeg_quadrants },
		    { "ui jpeg restart and grey", test_jpeg_restart_and_grey },
		    { "ui jpeg rejects", test_jpeg_rejects },
		    { "ui premultiply", test_premultiply },
		    { "ui run time images", test_run_time_images },
		    { "ui fallback font scripts", test_font_scripts },
		    { "ui projection", test_projection },
		    { "ui transform projection", test_transform_projection },
		    { "ui colour", test_colour },
		    { "ui world label order", test_label_order },
		    { "ui keys", test_keys },
		    { "ui sdl keys", test_sdl_keys },
		    { "ui sdl events", test_sdl_events },
		    { "ui dp ratio", test_dp_ratio },
		    { "hud dp ratio", test_hud_dp_ratio },
		    { "ui screen fade", test_screen_fade },
		    { "ui find field keys", test_find_field },
		    { "ui number steps", test_number_steps },
		    { "ui scaled steps", test_scaled_steps },
		    { "ui without device", test_ui_without_device },
		    { "ui screen entries", test_ui_screen_entries },
		    { "ui preload queued", test_ui_preload_queued },
		    { "ui events cross threads in order", test_ui_events_cross_thread },
		    { "ui events of a destroyed model", test_ui_events_destroyed_model },
		    { "ui events capacity", test_ui_events_capacity },
		    { "ui event arguments", test_ui_event_arguments },
		    { "ui lists", test_ui_lists },
		    { "ui model binder", test_ui_model_binder },
		    { "ui model binder method", test_ui_model_binder_method },
		    { "ui list shrinks", test_ui_list_shrinks },
		    { "ui long list closes", test_ui_long_list_closes },
		    { "ui hidden document idle", test_ui_hidden_document_idle },
		    { "ui text keeps layout", test_ui_text_keeps_layout },
		    { "hud hidden parts free space", test_hud_hidden_parts_free_space },
		    { "hud every part gives space back", test_hud_every_part_gives_space_back },
		    { "hud options panel fits", test_hud_options_panel_fits },
		    { "ui file paths", test_ui_file_paths },
		    { "ui clock", test_ui_clock },
		    { "test pointer", test_test_pointer },
		    { "frame recorder", test_frame_recorder },
		    { "hud speed", test_hud_speed },
		    { "hud registry", test_hud_registry },
		    { "hud updates", test_hud_updates },
		    { "hud comparison", test_hud_comparison },
		    { "hud gold", test_hud_gold },
		    { "hud reset rows", test_hud_reset_rows },
		    { "hud session", test_hud_session },
		    { "hud cost", test_hud_cost },
		    { "settings keys", test_settings_keys },
		    { "settings capture keys", test_capture_keys },
		    { "parked pointer", test_parked_pointer },
		    { "held keys don't act on the next screen", test_stale_keys_screens },
		    { "held keys stay the game's", test_stale_keys_game },
		    { "settings sections", test_settings_sections },
		    { "settings layout", test_settings_layout },
		    { "scroll spy", test_scroll_spy },
		    { "popup kept on screen", test_popup_top },
		    { "settings rows", test_settings_rows },
		    { "settings search", test_settings_search },
		    { "settings search keeps its rows", test_settings_search_rows },
		    { "settings closed changes", test_settings_closed_changes },
		    { "settings search screen", test_settings_search_screen },
		    { "settings feature reason", test_feature_reason },
		    { "settings feature rows", test_feature_settings },
		    { "settings render queue minimum", test_render_queue_minimum },
		    { "settings edits", test_settings_edits },
		    { "settings typed numbers", test_settings_typed_numbers },
		    { "settings placement rows", test_settings_placement_rows },
		    { "settings mod names", test_settings_mod_names },
		    { "settings choice", test_settings_choice },
		    { "dropdown", test_dropdown },
		    { "settings dropdown", test_settings_dropdown },
		    { "colour hex", test_colour_hex },
		    { "colour channels", test_colour_channels },
		    { "colour hsv", test_colour_hsv },
		    { "colour picker", test_colour_picker },
		    { "settings colour", test_settings_colour },
		    { "settings no profiles", test_settings_no_profiles },
		    { "settings subsections", test_settings_subsections },
		    { "settings about", test_settings_about },
		    { "ui sound picks", test_ui_sound_picks },
		    { "ui sound requests", test_ui_sound_requests },
		    { "settings menu sounds", test_menu_sound_settings },
		    { "settings steps", test_settings_steps },
		    { "display formats", test_display_formats },
		    { "menu view", test_menu_view },
		    { "menu screen", test_menu_screen },
		    { "menu import offer", test_menu_import_offer },
		    { "ui render states", test_render_states },
		    { "display gamma curve", test_monitor_gamma_curve },
		    { "display intensity", test_r_intensity_clamp },
		    { "display final pass mode", test_final_pass_display_mode },
		    { "present path", test_present_path },
		    { "display viewport scale", test_viewport_scale_rects },
		    { "display degenerate viewport", test_degenerate_viewport_clamp },
		    { "display commit patch", test_viewport_commit_signature },
		    { "display scale gate", test_viewport_scale_gate },
		};
	}

	// ui tests go here, in this file only.
	test_table_t ui_tests( ) noexcept {
		return make_table( tests );
	}
}

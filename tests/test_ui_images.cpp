#include "render/ui_image.h"
#include "render/ui_fonts.h"
#include "render/ui_images.h"
#include "render/picture_reader.h"
#include "render/render_d3d9.h"

#include "render/world_labels.h"
#include "test_support.h"
#include "tests.h"
#include "vtf/vtf.h"

#include <RmlUi/Core/Core.h>
#include <RmlUi/Core/FileInterface.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <map>
#include <optional>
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
                                         // top row: red opaque, green opaque.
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

			// one saved in several scans reads like any other.
			if( !decode_fixture( "progressive.jpg", image ) || image.m_pixels.empty( ) )
				return false;

			// cut inside the tables, nothing but the start marker, and noise
			// after it; a cut inside the coded data must not read past the end.
			const std::string whole = read_text( fixture_path( "fixtures/ui/quadrants_444.jpg" ) );
			const auto*       bytes = reinterpret_cast< const std::uint8_t* >( whole.data( ) );
			std::uint8_t      noise[ 64 ]{ 0xFF, 0xD8 };

			for( std::size_t index = 2; index < sizeof( noise ); ++index )
				noise[ index ] = static_cast< std::uint8_t >( index * 37 );

			if( whole.size( ) < 300 || decode_image( bytes, 100, image ) || decode_image( bytes, 2, image ) ||
			    decode_image( noise, sizeof( noise ), image ) || decode_image( nullptr, 0, image ) )
				return false;

			// this one only has to return.
			decode_image( bytes, whole.size( ) - 40, image );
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

		// is a point on the side that stays of all four planes?
		bool inside( const RECT& area, const D3DMATRIX& matrix, float x, float y ) {
			const float clip_x = x * matrix._11 + y * matrix._21 + matrix._41;
			const float clip_y = x * matrix._12 + y * matrix._22 + matrix._42;
			const float clip_w = x * matrix._14 + y * matrix._24 + matrix._44;

			for( const std::array< float, 4 >& plane : ui_clip_planes( area, matrix ) ) {
				if( plane[ 0 ] * clip_x + plane[ 1 ] * clip_y + plane[ 3 ] * clip_w < 0.0f )
					return false;
			}

			return true;
		}

		// a mask's planes keep what is inside its area, drawn straight or turned about its left side with perspective.
		bool test_clip_planes( ) {
			const D3DMATRIX projection = ui_projection( 1600.0f, 900.0f );
			const RECT      area{ 200, 100, 600, 700 };

			// column-major: x shrinks, and w grows with it.
			const float     turned[ 16 ]{ 0.99f, 0, 0, 0.0001f, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1 };
			const D3DMATRIX matrices[]{ projection, ui_transformed_projection( turned, projection ) };

			for( const D3DMATRIX& matrix : matrices ) {
				const bool kept = inside( area, matrix, 201.0f, 101.0f ) && inside( area, matrix, 599.0f, 699.0f );
				const bool cut  = !inside( area, matrix, 199.0f, 400.0f ) && !inside( area, matrix, 601.0f, 400.0f ) &&
				                 !inside( area, matrix, 400.0f, 99.0f ) && !inside( area, matrix, 400.0f, 701.0f );

				// a list's row scrolled out of view: nothing is left of it.
				const RECT outside{ 200, 300, 600, 100 };
				const bool gone = !inside( outside, matrix, 400.0f, 200.0f );

				if( !kept || !cut || !gone )
					return false;
			}

			return true;
		}

		// a box or a border of straight sides gets soft edges half a pixel to each side; anything else stays as it is.
		bool test_soft_shape( ) {
			const Rml::ColourbPremultiplied white( 255, 255 );
			const int                       indices[]{ 0, 3, 1, 1, 3, 2 };
			Rml::Vertex                     plain[]{ { { 10, 20 }, white, {} },
			                                         { { 60, 20 }, white, {} },
			                                         { { 60, 21 }, white, {} },
			                                         { { 10, 21 }, white, {} } };

			const std::optional< soft_shape_t > box = soft_shape( { plain, 4 }, { indices, 6 } );

			const bool soft = box && box->m_indices.size( ) == 30 &&
			                  box->m_vertices[ 0 ].position == Rml::Vector2f( 10.5f, 20.5f ) &&
			                  box->m_vertices[ 6 ].position == Rml::Vector2f( 60.5f, 21.5f ) &&
			                  box->m_vertices[ 0 ].colour == white && box->m_vertices[ 6 ].colour.alpha == 0;

			plain[ 2 ].tex_coord = { 1.0f, 1.0f };
			const bool picture   = !soft_shape( { plain, 4 }, { indices, 6 } );

			plain[ 2 ].tex_coord = { };
			plain[ 2 ].colour    = Rml::ColourbPremultiplied( 0, 255 );
			const bool gradient  = !soft_shape( { plain, 4 }, { indices, 6 } );

			plain[ 2 ].colour     = white;
			plain[ 2 ].position.x = 58.0f;
			const bool slanted    = !soft_shape( { plain, 4 }, { indices, 6 } );

			// a bar at 0% has no width.
			for( Rml::Vertex& vertex : plain )
				vertex.position.x = 10.0f;

			const bool empty = !soft_shape( { plain, 4 }, { indices, 6 } );

			return soft && picture && gradient && slanted && empty;
		}

		// the box around a key, as RmlUi makes it: four corners, the inner and the outer point of each, a pixel apart. its
		// lines fade to both sides, and the seams at its corners don't.
		bool test_soft_border( ) {
			const Rml::ColourbPremultiplied white( 255, 255 );
			const int                       indices[]{ 0, 2, 1, 1, 2, 3, 2, 4, 3, 3, 4, 5, 4, 6, 5, 5, 6, 7, 6, 0, 7, 7, 0, 1 };
			const Rml::Vertex               border[]{ { { 11, 21 }, white, {} }, { { 10, 20 }, white, {} }, { { 29, 21 }, white, {} }, { { 30, 20 }, white, {} }, { { 29, 39 }, white, {} }, { { 30, 40 }, white, {} }, { { 11, 39 }, white, {} }, { { 10, 40 }, white, {} } };

			const std::optional< soft_shape_t > shape = soft_shape( { border, 8 }, { indices, 24 } );
			if( !shape || shape->m_indices.size( ) != 24 + 8 * 6 )
				return false;

			// both points of a corner meet in the middle of the line, where it is full.
			const std::vector< Rml::Vertex >& soft = shape->m_vertices;
			const Rml::Vector2f               middle( 10.5f, 20.5f );

			return soft[ 0 ].position == middle && soft[ 1 ].position == middle && soft[ 0 ].colour == white &&
			       soft[ 8 ].position == Rml::Vector2f( 11.5f, 21.5f ) && soft[ 9 ].position == Rml::Vector2f( 9.5f, 19.5f ) &&
			       soft[ 8 ].colour.alpha == 0 && soft[ 9 ].colour.alpha == 0;
		}

		bool test_premultiply( ) {
			std::uint8_t pixels[]{ 255, 128, 0, 0, 200, 100, 50, 255, 255, 255, 255, 64 };
			premultiply_alpha( pixels, 3 );

			return pixels[ 0 ] == 0 && pixels[ 1 ] == 0 && pixels[ 4 ] == 200 && pixels[ 5 ] == 100 &&
			       pixels[ 8 ] == 64;
		}

		// one white pixel spreads evenly to every side, nothing gets lighter or darker as a whole, and a plain picture
		// stays as it is, up to its edges.
		bool test_blur( ) {
			image_t dot;
			dot.m_width  = 21;
			dot.m_height = 21;
			dot.m_pixels.assign( 21 * 21 * 4, 0 );
			dot.m_pixels[ ( 10 * 21 + 10 ) * 4 ] = 250;

			const image_t soft = blurred( dot, 1 );
			const auto    red  = [ &soft ]( std::size_t x, std::size_t y ) { return soft.m_pixels[ ( y * 21 + x ) * 4 ]; };

			const bool even = red( 10, 10 ) > red( 11, 10 ) && red( 11, 10 ) > 0 && red( 11, 10 ) == red( 9, 10 ) &&
			                  red( 11, 10 ) == red( 10, 11 ) && red( 11, 10 ) == red( 10, 9 );
			const bool ends = red( 14, 10 ) == 0 && red( 10, 14 ) == 0;

			image_t plain;
			plain.m_width  = 3;
			plain.m_height = 2;
			plain.m_pixels.assign( 3 * 2 * 4, 77 );

			return even && ends && blurred( plain, 2 ).m_pixels == plain.m_pixels && blurred( { }, 2 ).m_pixels.empty( );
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

		// a game texture stays in its blocks: the last level in the file is the full picture. kept as an image it comes back
		// whole, with the shape it is drawn in.
		bool test_game_texture( ) {
			sdk::VTFFileHeaderV7_2_t header{ };
			std::memcpy( header.fileTypeString, "VTF", 4 );
			header.width       = 8;
			header.height      = 4;
			header.numFrames   = 1;
			header.imageFormat = sdk::IMAGE_FORMAT_DXT1;

			// a smaller level of one block, then the picture's two.
			std::string file{ reinterpret_cast< const char* >( &header ), sizeof( header ) };
			file += std::string( 8, 's' ) + std::string( 8, 'l' ) + std::string( 8, 'r' );
			const auto decode = []( const std::string& bytes, image_t& out ) {
				return decode_vtf( reinterpret_cast< const std::uint8_t* >( bytes.data( ) ), bytes.size( ), out );
			};

			image_t    picture;
			const bool whole = decode( file, picture ) && picture.m_dxt1 && picture.m_width == 8 &&
			                   picture.m_height == 4 && picture.m_pixels.size( ) == 16 &&
			                   picture.m_pixels.front( ) == 'l' && picture.m_pixels.back( ) == 'r';

			picture.m_shown_width = 7;
			image_t    kept;
			const bool stored = add_ui_image( "game-texture", picture ) && !add_ui_image( "empty", image_t{ } ) &&
			                    find_ui_image( "?p2sr/image/game-texture", kept ) && kept.m_dxt1 &&
			                    kept.m_shown_width == 7 && kept.m_pixels == picture.m_pixels;
			remove_ui_image( "game-texture" );

			// cut short, in another format, or not a texture at all.
			const bool  cut                                            = !decode( file.substr( 0, sizeof( header ) + 15 ), picture ) && picture.m_pixels.empty( );
			std::string other                                          = file;
			other[ offsetof( sdk::VTFFileHeaderV7_2_t, imageFormat ) ] = sdk::IMAGE_FORMAT_BGRA8888;

			return whole && stored && cut && !decode( other, picture ) && !decode( "VTF", picture );
		}

		// one picture, "there.tga", read from memory.
		class OnePicture final : public Rml::FileInterface {
		public:
			OnePicture( ) {
				const std::uint8_t pixel[]{ 10, 20, 30, 255 };

				m_file = tga_header( 2, 1, 1, 32, 8 );
				m_file.insert( m_file.end( ), std::begin( pixel ), std::end( pixel ) );
				Rml::SetFileInterface( this );
			}

			~OnePicture( ) override {
				Rml::SetFileInterface( nullptr );
			}

			Rml::FileHandle Open( const Rml::String& path ) override {
				m_at = 0;
				return path == "there.tga" ? 1 : 0;
			}

			void Close( Rml::FileHandle ) override {
			}

			std::size_t Read( void* buffer, std::size_t size, Rml::FileHandle ) override {
				size = std::min( size, m_file.size( ) - m_at );
				std::memcpy( buffer, m_file.data( ) + m_at, size );
				m_at += size;

				return size;
			}

			bool Seek( Rml::FileHandle, long offset, int origin ) override {
				m_at = ( origin == SEEK_END ? m_file.size( ) : 0 ) + static_cast< std::size_t >( offset );
				return true;
			}

			std::size_t Tell( Rml::FileHandle ) override {
				return m_at;
			}

		private:
			std::vector< std::uint8_t > m_file;
			std::size_t                 m_at{ };
		};

		// a picture's file is read beside the frames: it isn't there when it is asked for, then it is, and it is taken once.
		bool test_picture_reader( ) {
			const OnePicture files;
			PictureReader    reader;
			image_t          picture;
			checks_t         check;

			// stop( ) lets it finish what it was asked for.
			check( !reader.ready( "there.tga" ) );
			reader.stop( );
			check( reader.ready( "there.tga" ) && !reader.take( "other.tga", picture ) );
			check( reader.take( "there.tga", picture ) && picture.m_width == 1 && picture.m_pixels[ 0 ] == 30 );
			check( !reader.take( "there.tga", picture ) );

			// a file that isn't there keeps nobody waiting, and the one asked for last counts.
			reader.ready( "there.tga" );
			reader.ready( "missing.tga" );
			reader.stop( );
			check( reader.ready( "missing.tga" ) && !reader.take( "missing.tga", picture ) );
			check( !reader.take( "there.tga", picture ) );

			return check.m_passed;
		}

		constexpr test_t tests[]{
		    { "ui tga uncompressed", test_tga_uncompressed },
		    { "ui tga rle", test_tga_rle },
		    { "ui tga rejects", test_tga_rejects },
		    { "ui png encode", test_png_encode },
		    { "ui jpeg quadrants", test_jpeg_quadrants },
		    { "ui jpeg restart and grey", test_jpeg_restart_and_grey },
		    { "ui jpeg rejects", test_jpeg_rejects },
		    { "ui game texture", test_game_texture },
		    { "ui premultiply", test_premultiply },
		    { "ui blur", test_blur },
		    { "ui run time images", test_run_time_images },
		    { "ui picture reader", test_picture_reader },
		    { "ui fallback font scripts", test_font_scripts },
		    { "ui projection", test_projection },
		    { "ui transform projection", test_transform_projection },
		    { "ui clip planes", test_clip_planes },
		    { "ui soft shape", test_soft_shape },
		    { "ui soft border", test_soft_border },
		    { "ui colour", test_colour },
		    { "ui world label order", test_label_order },
		};
	}

	const add_tests_t add{ tests };
}

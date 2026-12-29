#include "restart_cover_picture.h"

#include "test_support.h"
#include "tests.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

// the picture of a restart's cover window: read, scaled, its bar found, and the bar moved on.
namespace p2sr::tests {
	namespace {
		// the switching screen's colours as the back buffer holds them (screens/boot/boot.rcss, theme/components.rcss).
		constexpr std::uint32_t background{ 0x0e0f11 };
		constexpr std::uint32_t dark_edge{ 0x070808 };
		constexpr std::uint32_t mark{ 0xecedef };
		constexpr std::uint32_t track{ 0x272729 };
		constexpr std::uint32_t fill{ 0x5b9dff };

		// the bar in a window: its columns and rows, how many columns are filled, and how many the first and the last
		// row lack at each rounded end.
		struct drawn_bar_t {
			std::int32_t m_width, m_height;
			std::int32_t m_left, m_right;
			std::int32_t m_top, m_bottom;
			std::int32_t m_fill;
			std::int32_t m_cut;
		};

		// what the UI draws at 8 %, measured in its own pictures.
		constexpr drawn_bar_t small_window{ 640, 360, 230, 410, 342, 344, 14, 0 };
		constexpr drawn_bar_t medium_window{ 1280, 720, 460, 820, 684, 687, 29, 0 };
		constexpr drawn_bar_t large_window{ 1920, 1080, 690, 1230, 1026, 1030, 43, 1 };
		constexpr drawn_bar_t narrow_window{ 640, 480, 200, 440, 456, 458, 19, 0 };

		os::cover_picture_t draw( const drawn_bar_t& bar ) {
			os::cover_picture_t cover;
			cover.m_width  = bar.m_width;
			cover.m_height = bar.m_height;
			cover.m_picture.assign( static_cast< std::size_t >( bar.m_width ) * bar.m_height, background );

			// the first column is darker in what the game saved on Linux.
			for( std::int32_t y = 0; y < bar.m_height; ++y )
				cover.m_picture[ static_cast< std::size_t >( y ) * bar.m_width ] = dark_edge;

			// the mark right above the bar, from 81.25 to 93.75 % of the height.
			for( std::int32_t y = bar.m_height * 13 / 16; y < ( bar.m_height * 15 + 15 ) / 16; ++y ) {
				std::uint32_t* row = cover.m_picture.data( ) + static_cast< std::size_t >( y ) * bar.m_width;
				std::fill( row + bar.m_left, row + bar.m_right, mark );
			}

			// the track, and the fill over its start.
			for( std::int32_t y = bar.m_top; y < bar.m_bottom; ++y ) {
				const bool         edge = y == bar.m_top || y == bar.m_bottom - 1;
				const std::int32_t cut  = edge ? bar.m_cut : 0;
				std::uint32_t*     row  = cover.m_picture.data( ) + static_cast< std::size_t >( y ) * bar.m_width;
				std::fill( row + bar.m_left + cut, row + bar.m_right - cut, track );

				if( bar.m_fill > 0 )
					std::fill( row + bar.m_left + cut, row + bar.m_left + bar.m_fill - cut, fill );
			}

			cover.m_from = 8.0f;
			cover.m_bar  = os::find_cover_bar( cover );

			return cover;
		}

		bool same_bar( const os::cover_bar_t& found, const drawn_bar_t& bar ) {
			const bool rows    = found.m_top == bar.m_top && found.m_bottom == bar.m_bottom;
			const bool columns = found.m_left == bar.m_left && found.m_right == bar.m_right;
			const bool cap     = found.m_cap == bar.m_bottom - bar.m_top;

			return found.m_found && rows && columns && cap && found.m_end == bar.m_left + bar.m_fill - found.m_cap;
		}

		// the filled columns of a frame's row.
		std::int32_t filled( const os::cover_picture_t& cover, std::int32_t y ) {
			const std::uint32_t* row = cover.m_frame.data( ) + static_cast< std::size_t >( y ) * cover.m_width;
			return static_cast< std::int32_t >( std::count( row, row + cover.m_width, fill ) );
		}

		// the bar is found in small and large windows, with square and with round ends.
		bool test_finds_bar( ) {
			return same_bar( draw( small_window ).m_bar, small_window ) &&
			       same_bar( draw( medium_window ).m_bar, medium_window ) &&
			       same_bar( draw( large_window ).m_bar, large_window );
		}

		// a picture without a bar, or whose bar is empty or full, stays as it is.
		bool test_no_bar( ) {
			drawn_bar_t nothing = medium_window;
			nothing.m_bottom    = nothing.m_top;

			drawn_bar_t empty = medium_window;
			empty.m_fill      = 0;

			drawn_bar_t full = medium_window;
			full.m_fill      = full.m_right - full.m_left;

			for( const drawn_bar_t& bar : { nothing, empty, full } ) {
				os::cover_picture_t cover = draw( bar );
				os::compose_cover( cover, 50.0f );

				if( cover.m_bar.m_found || cover.m_frame != cover.m_picture )
					return false;
			}

			// one column has no middle to look down.
			os::cover_picture_t narrow;
			narrow.m_width   = 1;
			narrow.m_height  = 2;
			narrow.m_picture = { mark, fill };

			return !os::find_cover_bar( narrow ).m_found;
		}

		// the fill grows by the percent of the track and keeps its rounded end; nothing beside the bar changes.
		bool moves( const drawn_bar_t& bar ) {
			os::cover_picture_t cover = draw( bar );

			// not backwards, and not at the picture's own percent.
			for( const float percent : { 0.0f, 8.0f } ) {
				if( os::compose_cover( cover, percent ) || cover.m_frame != cover.m_picture )
					return false;
			}

			// on by 20 percent of the track: every row as many columns longer.
			const bool         moved  = os::compose_cover( cover, 28.0f );
			const std::int32_t middle = ( bar.m_top + bar.m_bottom ) / 2;
			const std::int32_t length = bar.m_right - bar.m_left;
			const std::int32_t on     = filled( cover, middle ) - bar.m_fill;

			if( !moved || on != length / 5 || filled( cover, bar.m_top ) - bar.m_fill != on - 2 * bar.m_cut )
				return false;

			// what is there now is what the UI draws with that fill.
			drawn_bar_t later = bar;
			later.m_fill += on;
			return cover.m_frame == draw( later ).m_picture;
		}

		bool test_moves_bar( ) {
			return moves( small_window ) && moves( medium_window ) && moves( large_window );
		}

		// only a step of a whole column changes the frame, which stays where it is in memory, and a step back leaves nothing
		// of the one before.
		bool test_moves_in_place( ) {
			os::cover_picture_t cover = draw( large_window );
			const bool          still = !os::compose_cover( cover, 8.0f );

			const std::uint32_t* const pixels = cover.m_frame.data( );
			const bool                 on     = os::compose_cover( cover, 28.0f );
			const bool                 again  = os::compose_cover( cover, 28.01f );
			const bool                 back   = os::compose_cover( cover, 8.0f );

			const bool steps = still && on && !again && back;
			return steps && cover.m_frame.data( ) == pixels && cover.m_frame == cover.m_picture;
		}

		// at the end its rounded end stops where the track's begins.
		bool test_stops_at_the_end( ) {
			os::cover_picture_t cover = draw( large_window );
			os::compose_cover( cover, 1000.0f );

			drawn_bar_t last = large_window;
			last.m_fill      = last.m_right - last.m_left - 2 * cover.m_bar.m_cap;
			return cover.m_frame == draw( last ).m_picture;
		}

		// two colours beside each other, or one above the other, over four pixels: the places in between are mixed from both.
		bool test_scales( ) {
			const std::vector< std::uint32_t > row{ 0x000000, 0x203f10, 0x60bf30, 0x80ff40 };

			os::cover_picture_t beside;
			beside.m_width     = 2;
			beside.m_height    = 1;
			beside.m_picture   = { 0x000000, 0x80ff40 };
			const bool columns = os::scale_cover_picture( beside, 4, 1 ) && beside.m_picture == row;

			os::cover_picture_t above;
			above.m_width   = 1;
			above.m_height  = 2;
			above.m_picture = { 0x000000, 0x80ff40 };
			const bool rows = os::scale_cover_picture( above, 1, 4 ) && above.m_picture == row;

			return columns && beside.m_width == 4 && beside.m_height == 1 && rows && above.m_width == 1 && above.m_height == 4;
		}

		// whether a picture of one pixel can be made that large.
		bool scales_to( std::int32_t width, std::int32_t height ) {
			os::cover_picture_t cover;
			cover.m_width   = 1;
			cover.m_height  = 1;
			cover.m_picture = { fill };
			return os::scale_cover_picture( cover, width, height );
		}

		// a window without a size, and one that would need more memory than the program has.
		bool test_refuses_sizes( ) {
			const bool none      = scales_to( 0, 1 ) || scales_to( 1, 0 ) || scales_to( -2, -2 );
			const bool too_large = scales_to( 16385, 1 ) || scales_to( 1, 16385 ) || scales_to( 16384, 16384 );
			return !none && !too_large && scales_to( 16384, 1 );
		}

		// a smaller window's picture in a larger one: moving its bar on there gives what the larger picture would be with a
		// bar that was drawn further on.
		bool moves_scaled( const drawn_bar_t& bar, std::int32_t width, std::int32_t height ) {
			os::cover_picture_t cover = draw( bar );
			if( !os::scale_cover_picture( cover, width, height ) || !os::compose_cover( cover, 28.0f ) )
				return false;

			// on by 20 percent of the track.
			drawn_bar_t later = bar;
			later.m_fill += ( bar.m_right - bar.m_left ) / 5;

			os::cover_picture_t expected = draw( later );
			return os::scale_cover_picture( expected, width, height ) && cover.m_frame == expected.m_picture;
		}

		// the narrow window's bar is stretched more sideways than upwards.
		bool test_moves_scaled_bar( ) {
			return moves_scaled( medium_window, 1920, 1080 ) && moves_scaled( large_window, 3840, 2160 ) &&
			       moves_scaled( narrow_window, 2560, 1080 ) && moves_scaled( narrow_window, 3840, 2160 );
		}

		// from the picture's percent towards 30, never past it or back; a bar that is further stays.
		bool test_eases( ) {
			float last = os::cover_percent_after( 8.0f, 0.0f );
			if( last != 8.0f )
				return false;

			for( int step = 1; step <= 100; ++step ) {
				const float now = os::cover_percent_after( 8.0f, static_cast< float >( step ) / 10.0f );
				if( now <= last || now >= 30.0f )
					return false;

				last = now;
			}

			return std::fabs( os::cover_percent_after( 8.0f, 1.0f ) - 15.253f ) < 0.01f &&
			       os::cover_percent_after( 45.0f, 5.0f ) == 45.0f;
		}

		// a BMP as save_back_buffer writes it, with a few of its fields to change. start is where its pixels are.
		std::string bmp( std::int32_t width, std::int32_t height, char bits, std::size_t pixels, std::uint32_t start = 54 ) {
			std::string file( 54, '\0' );
			file[ 0 ]  = 'B';
			file[ 1 ]  = 'M';
			file[ 14 ] = 40;
			file[ 26 ] = 1;
			file[ 28 ] = bits;
			std::memcpy( &file[ 10 ], &start, 4 );
			std::memcpy( &file[ 18 ], &width, 4 );
			std::memcpy( &file[ 22 ], &height, 4 );

			for( std::size_t index = 0; index < pixels; ++index ) {
				const std::uint32_t pixel = static_cast< std::uint32_t >( index ) * 0x010203u;
				file.append( reinterpret_cast< const char* >( &pixel ), 4 );
			}

			return file;
		}

		// a top-down 32-bit picture is read whole; any other file isn't one.
		bool test_reads_picture( ) {
			const TempFolder    folder{ "restart_cover" };
			const std::string   path = folder.file( "restart_cover.bmp" );
			os::cover_picture_t cover;

			if( !write_file( path, bmp( 4, -3, 32, 12 ) ) || !os::read_cover_picture( path, cover ) )
				return false;

			const bool whole = cover.m_width == 4 && cover.m_height == 3 && cover.m_picture.size( ) == 12;
			if( !whole || cover.m_picture[ 0 ] != 0 || cover.m_picture[ 11 ] != 11 * 0x010203u )
				return false;

			// one pixel short, bottom-up, 24 bits, no size, and pixels that start so far behind the file's end that 32 bits
			// have a small number for their end.
			std::vector< std::string > broken{ bmp( 4, -3, 32, 11 ), bmp( 4, 3, 32, 12 ), bmp( 4, -3, 24, 12 ), bmp( 0, -3, 32, 12 ),
			                                   bmp( 4, -3, 32, 12, 0xfffffff0 ) };

			// not a BMP, and one that ends in its header.
			broken.push_back( bmp( 4, -3, 32, 12 ) );
			broken.back( )[ 0 ] = 'P';
			broken.push_back( "BM" );

			for( const std::string& file : broken ) {
				if( !write_file( path, file ) || os::read_cover_picture( path, cover ) )
					return false;
			}

			return !os::read_cover_picture( folder.file( "missing.bmp" ), cover );
		}

		const test_t tests[]{
		    { "finds_bar", &test_finds_bar },
		    { "no_bar", &test_no_bar },
		    { "moves_bar", &test_moves_bar },
		    { "moves_in_place", &test_moves_in_place },
		    { "stops_at_the_end", &test_stops_at_the_end },
		    { "scales", &test_scales },
		    { "refuses_sizes", &test_refuses_sizes },
		    { "moves_scaled_bar", &test_moves_scaled_bar },
		    { "eases", &test_eases },
		    { "reads_picture", &test_reads_picture },
		};
	}

	test_table_t restart_cover_tests( ) noexcept {
		return make_table( tests );
	}
}

#include "restart_cover_picture.h"

#include "files.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <cstring>
#include <utility>

namespace p2sr::os {
	namespace {
		// the bar eases from the picture's towards ease_target with this time
		// constant: what is left of the old game's exit and the new game's
		// start before its first frame, about a third of a restart.
		constexpr float ease_target{ 30.0f };
		constexpr float ease_seconds{ 2.5f };

		// a BMP's file header and info header.
		constexpr std::size_t bmp_header_size{ 54 };

		// the largest picture: twice what an 8K monitor has.
		constexpr std::int32_t max_side{ 16384 };
		constexpr std::int32_t max_pixels{ 64 * 1024 * 1024 };

		bool usable_size( std::int32_t width, std::int32_t height ) {
			if( width <= 0 || height <= 0 )
				return false;

			return width <= max_side && height <= max_side && width * height <= max_pixels;
		}

		// a number of a BMP's headers. both systems are little-endian, as the file is.
		template < typename value_t >
		value_t header_value( const std::string& bytes, std::size_t at ) {
			value_t value{ };
			std::memcpy( &value, bytes.data( ) + at, sizeof( value ) );

			return value;
		}

		bool differs( std::uint32_t a, std::uint32_t b, std::int32_t threshold ) {
			std::int32_t sum = 0;

			for( int shift = 0; shift < 24; shift += 8 )
				sum += std::abs( static_cast< std::int32_t >( ( a >> shift ) & 0xFF ) -
				                 static_cast< std::int32_t >( ( b >> shift ) & 0xFF ) );

			return sum > threshold;
		}

		// a place between two pixels: how much of the second one goes in, of 256.
		struct place_t {
			std::int32_t  m_first, m_second;
			std::uint32_t m_part;
		};

		// where a pixel of the scaled row or column lies in the saved one: from middle to middle, in 256ths of a pixel.
		place_t place_in_saved( std::int32_t pixel, std::int32_t size, std::int32_t saved_size ) {
			const std::int64_t middle = ( 2 * std::int64_t{ pixel } + 1 ) * saved_size * 128 / size - 128;
			const std::int32_t parts  = static_cast< std::int32_t >( std::max< std::int64_t >( middle, 0 ) );

			place_t place{ };
			place.m_first  = parts / 256;
			place.m_second = std::min< std::int32_t >( place.m_first + 1, saved_size - 1 );
			place.m_part   = static_cast< std::uint32_t >( parts % 256 );

			return place;
		}

		std::uint32_t mixed( std::uint32_t a, std::uint32_t b, std::uint32_t part ) {
			const std::uint32_t red_blue = ( a & 0xFF00FF ) * ( 256 - part ) + ( b & 0xFF00FF ) * part;
			const std::uint32_t green    = ( a & 0x00FF00 ) * ( 256 - part ) + ( b & 0x00FF00 ) * part;

			return ( ( red_blue >> 8 ) & 0xFF00FF ) | ( ( green >> 8 ) & 0x00FF00 );
		}

		// where a saved row or column starts once size pixels are made of saved_size, rounded down or up.
		std::int32_t scaled_floor( std::int32_t place, std::int32_t size, std::int32_t saved_size ) {
			return static_cast< std::int32_t >( std::int64_t{ place } * size / saved_size );
		}

		std::int32_t scaled_ceil( std::int32_t place, std::int32_t size, std::int32_t saved_size ) {
			return static_cast< std::int32_t >( ( std::int64_t{ place } * size + saved_size - 1 ) / saved_size );
		}

		// the saved picture's bar in the scaled one. the rows right above and below it are mixed with it there, so they
		// belong to it too.
		cover_bar_t scaled_bar( const cover_picture_t& cover, std::int32_t width, std::int32_t height ) {
			cover_bar_t bar = cover.m_bar;
			bar.m_top       = scaled_floor( std::max< std::int32_t >( bar.m_top - 1, 0 ), height, cover.m_height );
			bar.m_bottom    = scaled_ceil( std::min< std::int32_t >( bar.m_bottom + 1, cover.m_height ), height, cover.m_height );
			bar.m_left      = scaled_floor( bar.m_left, width, cover.m_width );
			bar.m_right     = scaled_ceil( bar.m_right, width, cover.m_width );
			bar.m_end       = scaled_floor( bar.m_end, width, cover.m_width );
			bar.m_cap       = scaled_ceil( bar.m_cap, width, cover.m_width );

			return bar;
		}

		// how many columns further on the bar is at percent, at most to where its rounded end meets the track's.
		std::int32_t shift_at( const cover_picture_t& cover, float percent ) {
			const cover_bar_t& bar = cover.m_bar;
			if( !bar.m_found )
				return 0;

			const float        length = static_cast< float >( bar.m_right - bar.m_left );
			const float        moved  = ( percent - cover.m_from ) / 100.0f * length + 0.5f;
			const std::int32_t limit  = bar.m_right - bar.m_cap - ( bar.m_end + 2 * bar.m_cap );
			const std::int32_t shift  = std::min< std::int32_t >( limit, static_cast< std::int32_t >( moved ) );

			return std::max< std::int32_t >( shift, 0 );
		}
	}

	bool read_cover_picture( const std::string& path, cover_picture_t& cover ) {
		std::string bytes;

		if( !read_file( path, bytes, 256 * 1024 * 1024 ) || bytes.size( ) < bmp_header_size )
			return false;

		if( bytes[ 0 ] != 'B' || bytes[ 1 ] != 'M' || header_value< std::uint16_t >( bytes, 28 ) != 32 )
			return false;

		// a negative height is a top-down picture.
		const auto         start  = header_value< std::uint32_t >( bytes, 10 );
		const auto         width  = header_value< std::int32_t >( bytes, 18 );
		const std::int32_t height = -header_value< std::int32_t >( bytes, 22 );
		if( !usable_size( width, height ) )
			return false;

		// are all its pixels in the file?
		const std::size_t pixels = static_cast< std::size_t >( width ) * static_cast< std::size_t >( height );
		if( start > bytes.size( ) || bytes.size( ) - start < pixels * 4 )
			return false;

		cover.m_width  = width;
		cover.m_height = height;
		cover.m_picture.resize( pixels );
		std::memcpy( cover.m_picture.data( ), bytes.data( ) + start, pixels * 4 );

		return true;
	}

	cover_bar_t find_cover_bar( const cover_picture_t& cover ) {
		const std::int32_t width  = cover.m_width;
		const std::int32_t height = cover.m_height;
		const auto         pixel  = [ & ]( std::int32_t x, std::int32_t y ) {
            return cover.m_picture[ static_cast< std::size_t >( y ) * width + x ];
		};

		// the edge it is told from is the picture's second column.
		if( width < 2 )
			return { };

		// down the middle from just under the mark: the bar's rows.
		cover_bar_t        bar{ };
		const std::int32_t middle = width / 2;
		std::int32_t       y      = height * 94 / 100;
		while( y < height && !differs( pixel( middle, y ), pixel( 1, y ), 8 ) )
			++y;

		bar.m_top = y;
		while( y < height && differs( pixel( middle, y ), pixel( 1, y ), 8 ) )
			++y;

		bar.m_bottom = y;
		if( bar.m_top >= height || bar.m_bottom - bar.m_top < 1 )
			return { };

		// along the bar from the middle: the track's columns.
		const std::int32_t  row        = ( bar.m_top + bar.m_bottom ) / 2;
		const std::uint32_t background = pixel( 1, row );
		std::int32_t        x          = middle;
		while( x > 0 && differs( pixel( x - 1, row ), background, 8 ) )
			--x;

		bar.m_left = x;
		x          = middle;
		while( x < width && differs( pixel( x, row ), background, 8 ) )
			++x;

		bar.m_right = x;

		// the fill's colour, read far enough in to be past its rounded left end. it goes on as long as the row has that colour.
		bar.m_cap               = std::max< std::int32_t >( 1, bar.m_bottom - bar.m_top );
		const std::int32_t body = bar.m_left + bar.m_cap;
		if( body >= bar.m_right )
			return { };

		const std::uint32_t fill = pixel( body, row );
		x                        = body;
		while( x < bar.m_right && !differs( pixel( x, row ), fill, 24 ) )
			++x;

		bar.m_end   = x - bar.m_cap;
		bar.m_found = bar.m_end > body && x + bar.m_cap < bar.m_right;

		return bar;
	}

	bool scale_cover_picture( cover_picture_t& cover, std::int32_t width, std::int32_t height ) {
		if( !usable_size( width, height ) )
			return false;

		if( width == cover.m_width && height == cover.m_height )
			return true;

		// the columns' places are the same in every row.
		std::vector< place_t > columns;

		for( std::int32_t x = 0; x < width; ++x )
			columns.push_back( place_in_saved( x, width, cover.m_width ) );

		// each pixel from the four around its place.
		std::vector< std::uint32_t > scaled;
		scaled.reserve( static_cast< std::size_t >( width ) * height );

		for( std::int32_t y = 0; y < height; ++y ) {
			const place_t        row   = place_in_saved( y, height, cover.m_height );
			const std::uint32_t* above = cover.m_picture.data( ) + static_cast< std::size_t >( row.m_first ) * cover.m_width;
			const std::uint32_t* below = cover.m_picture.data( ) + static_cast< std::size_t >( row.m_second ) * cover.m_width;

			for( const place_t& column : columns ) {
				const std::uint32_t upper = mixed( above[ column.m_first ], above[ column.m_second ], column.m_part );
				const std::uint32_t lower = mixed( below[ column.m_first ], below[ column.m_second ], column.m_part );
				scaled.push_back( mixed( upper, lower, row.m_part ) );
			}
		}

		cover.m_bar     = scaled_bar( cover, width, height );
		cover.m_width   = width;
		cover.m_height  = height;
		cover.m_picture = std::move( scaled );

		return true;
	}

	float cover_percent_after( float from, float seconds ) {
		const float target = std::max< float >( from, ease_target );
		return target - ( target - from ) * std::exp( -seconds / ease_seconds );
	}

	bool compose_cover( cover_picture_t& cover, float percent ) {
		if( cover.m_frame.empty( ) )
			cover.m_frame = cover.m_picture;

		const std::int32_t shift = shift_at( cover, percent );
		if( shift == cover.m_shift )
			return false;

		cover.m_shift = shift;

		// the bar's rows as they were, with the last column of the fill's body again and again, then its rounded end.
		const cover_bar_t& bar = cover.m_bar;

		for( std::int32_t y = bar.m_top; y < bar.m_bottom; ++y ) {
			const std::uint32_t* from = cover.m_picture.data( ) + static_cast< std::size_t >( y ) * cover.m_width;
			std::uint32_t*       to   = cover.m_frame.data( ) + static_cast< std::size_t >( y ) * cover.m_width;

			std::copy_n( from, cover.m_width, to );
			std::fill_n( to + bar.m_end, shift, from[ bar.m_end - 1 ] );
			std::copy_n( from + bar.m_end, 2 * bar.m_cap, to + bar.m_end + shift );
		}

		return true;
	}
}

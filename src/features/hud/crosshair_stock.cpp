#include "crosshair_shapes.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <iterator>

// the game's own crosshair and portal indicator as Settings' preview shows them: drawn here, the way the game draws its own
// (docs/re/crosshair.md, which also says where the numbers come from).
namespace p2sr::crosshair {
	namespace {
		struct corner_t {
			float m_x;
			float m_y;
		};

		// the game draws each bracket of its portal indicator from two pictures this large: one of its outline, and over
		// that, once its portal is placed, one that is filled too. ours are taken to the screen as the game does it.
		constexpr std::int32_t bracket_width{ 44 };
		constexpr std::int32_t bracket_height{ 64 };

		// how opaque each pixel is, rows top first.
		using bracket_picture_t = std::array< float, bracket_width * bracket_height >;

		struct bracket_pictures_t {
			bracket_picture_t        m_outline;
			bracket_picture_t        m_filled;
			std::array< float, 256 > m_menu_opacity;  // what the menu needs for the look of each opacity, 0 to 255 of 255
		};

		// the middle of the blue bracket's outline in them. the orange one is the same, turned by half a circle.
		constexpr corner_t outline_corners[]{
		    { 3.1f, 62.7f },
		    { 1.5f, 52.9f },
		    { 1.3f, 43.1f },
		    { 2.4f, 33.7f },
		    { 4.5f, 25.2f },
		    { 8.0f, 16.6f },
		    { 12.2f, 9.8f },
		    { 16.8f, 5.3f },
		    { 21.3f, 2.6f },
		    { 25.1f, 1.4f },
		    { 30.8f, 1.4f },
		    { 36.3f, 3.4f },
		    { 41.6f, 7.6f },
		    { 42.9f, 9.9f },
		    { 41.6f, 11.2f },
		    { 36.0f, 8.5f },
		    { 30.4f, 8.5f },
		    { 25.7f, 10.4f },
		    { 20.6f, 14.3f },
		    { 16.3f, 19.5f },
		    { 12.5f, 26.0f },
		    { 9.1f, 34.0f },
		    { 6.9f, 42.0f },
		    { 5.6f, 50.2f },
		    { 5.6f, 62.2f },
		};

		// the outline's width, and how far inside of its middle the filling starts.
		constexpr float line_width{ 0.75f };
		constexpr float fill_depth{ 1.2f };

		// how many of its columns and rows the game shows: a little less than the whole picture.
		constexpr float shown_columns{ 42.83f };
		constexpr float shown_rows{ 62.0f };

		// where the brackets' middles are from the centre pixel at the stock size, blue up and left, orange down and right.
		constexpr float bracket_x{ 6.0f };
		constexpr float bracket_y{ 10.0f };

		// how opaque the game draws the outline.
		constexpr float outline_opacity{ 150.0f / 255.0f };

		// the game mixes colours in linear light and the menu doesn't: an opacity to this power comes closest to the same look,
		// over bright and dark pictures together.
		constexpr float menu_opacity_power{ 0.6f };

		// one bracket as it is drawn: 1 as in the pictures or -1 turned round, the column of each picture that its middle
		// shows, which differ by a part of a pixel in the game, and whether its portal is placed.
		struct bracket_t {
			float m_colour[ 3 ];
			float m_turn;
			float m_outline_column;
			float m_filled_column;
			bool  m_placed;
		};

		constexpr bracket_t blue_bracket{ { 111.0f, 184.0f, 255.0f }, 1.0f, 22.4f, 22.0f, true };
		constexpr bracket_t orange_bracket{ { 255.0f, 184.0f, 86.0f }, -1.0f, 21.8f, 22.2f, false };

		// how far a point is inside the outline's middle, or outside it below 0.
		float depth_in_bracket( float x, float y ) noexcept {
			float nearest = 1e9f;  // squared
			bool  inside  = false;

			for( std::size_t index = 0; index < std::size( outline_corners ); ++index ) {
				const corner_t& from = outline_corners[ index ];
				const corner_t& to   = outline_corners[ ( index + 1 ) % std::size( outline_corners ) ];
				const float     dx   = to.m_x - from.m_x;
				const float     dy   = to.m_y - from.m_y;

				// the edge's point closest to it.
				const float along  = ( ( x - from.m_x ) * dx + ( y - from.m_y ) * dy ) / ( dx * dx + dy * dy );
				const float part   = std::clamp( along, 0.0f, 1.0f );
				const float away_x = from.m_x + part * dx - x;
				const float away_y = from.m_y + part * dy - y;
				nearest            = std::min( nearest, away_x * away_x + away_y * away_y );

				// a line to the right of it crosses the edge.
				if( ( from.m_y > y ) != ( to.m_y > y ) && x < from.m_x + ( y - from.m_y ) * dx / dy )
					inside = !inside;
			}

			const float depth = std::sqrt( nearest );
			return inside ? depth : -depth;
		}

		// both pictures of the blue bracket, and the menu's opacities.
		bracket_pictures_t draw_bracket_pictures( ) noexcept {
			bracket_pictures_t pictures{ };

			for( std::size_t index = 0; index < pictures.m_outline.size( ); ++index ) {
				const float x     = static_cast< float >( index % bracket_width ) + 0.5f;
				const float y     = static_cast< float >( index / bracket_width ) + 0.5f;
				const float depth = depth_in_bracket( x, y );

				// a pixel either covers in part shows that part of it.
				const float line = std::clamp( ( line_width + 1.0f ) * 0.5f - std::fabs( depth ), 0.0f, line_width );
				const float fill = std::clamp( depth - fill_depth, 0.0f, 1.0f );

				pictures.m_outline[ index ] = line;
				pictures.m_filled[ index ]  = std::max( line, fill );
			}

			// a large one has too many pixels to work this out for each.
			for( std::size_t opacity = 0; opacity < pictures.m_menu_opacity.size( ); ++opacity )
				pictures.m_menu_opacity[ opacity ] = std::pow( static_cast< float >( opacity ) / 255.0f, menu_opacity_power );

			return pictures;
		}

		using bracket_row_t = std::array< float, bracket_width >;

		// how opaque a picture is at a height of it, a column after the other: the rows above and below it, each by how near it is.
		bracket_row_t row_at( const bracket_picture_t& picture, float y ) noexcept {
			bracket_row_t row{ };

			// past the edge there is nothing.
			if( y < 0.5f || y >= bracket_height - 0.5f )
				return row;

			const auto         top   = static_cast< std::int32_t >( y - 0.5f );
			const float        down  = y - 0.5f - static_cast< float >( top );
			const float* const upper = picture.data( ) + top * bracket_width;
			const float* const lower = upper + bracket_width;

			for( std::size_t column = 0; column < row.size( ); ++column )
				row[ column ] = upper[ column ] + ( lower[ column ] - upper[ column ] ) * down;

			return row;
		}

		// and at a point of that row.
		float opacity_at( const bracket_row_t& row, float x ) noexcept {
			if( x < 0.5f || x >= bracket_width - 0.5f )
				return 0.0f;

			const auto  left   = static_cast< std::size_t >( x - 0.5f );
			const float across = x - 0.5f - static_cast< float >( left );

			return row[ left ] + ( row[ left + 1 ] - row[ left ] ) * across;
		}

		// the first and the last column with anything in it, -1 both when there is none.
		struct columns_t {
			float m_first;
			float m_last;
		};

		columns_t drawn_columns( const bracket_row_t& row ) noexcept {
			columns_t columns{ -1.0f, -1.0f };

			for( std::size_t column = 0; column < row.size( ); ++column ) {
				if( row[ column ] <= 0.0f )
					continue;

				columns.m_last = static_cast< float >( column );
				if( columns.m_first < 0.0f )
					columns.m_first = columns.m_last;
			}

			return columns;
		}

		// one bracket over the image, its pictures stretched to the scale as the game stretches its own.
		void rasterize_bracket( const bracket_t& bracket, const bracket_pictures_t& pictures, float scale, image_t& image ) noexcept {
			// its size and its place in the image, whole pixels as in the game.
			const float        turn   = bracket.m_turn;
			const auto         width  = static_cast< std::int32_t >( bracket_width * scale );
			const auto         height = static_cast< std::int32_t >( bracket_height * scale );
			const auto         away_x = static_cast< std::int32_t >( turn * std::round( bracket_x * scale ) );
			const auto         away_y = static_cast< std::int32_t >( turn * std::round( bracket_y * scale ) );
			const std::int32_t left   = image.m_width / 2 - away_x - width / 2;
			const std::int32_t top    = image.m_height / 2 - away_y - height / 2;
			const std::int32_t right  = std::min( left + width, image.m_width );
			const std::int32_t bottom = std::min( top + height, image.m_height );

			// how far a pixel of the image goes in the pictures, and where they are at the image's first one.
			const float step_x       = turn * shown_columns / static_cast< float >( width );
			const float step_y       = turn * shown_rows / static_cast< float >( height );
			const float first_column = ( 0.5f - static_cast< float >( left ) - static_cast< float >( width ) * 0.5f ) * step_x;
			const float first_row    = ( 0.5f - static_cast< float >( top ) - static_cast< float >( height ) * 0.5f ) * step_y;

			for( std::int32_t y = std::max( top, 0 ); y < bottom; ++y ) {
				const float         row     = bracket_height * 0.5f + first_row + static_cast< float >( y ) * step_y;
				const bracket_row_t outline = row_at( pictures.m_outline, row );
				const bracket_row_t filled  = row_at( pictures.m_filled, row );

				// most of a row is empty, which would be slow for a large one. where the outline is, the filled picture has
				// something too, at most one column away.
				const columns_t drawn = drawn_columns( filled );
				if( drawn.m_first < 0.0f )
					continue;

				const float        one_end   = ( drawn.m_first - 1.0f - bracket.m_filled_column - first_column ) / step_x;
				const float        other_end = ( drawn.m_last + 2.0f - bracket.m_filled_column - first_column ) / step_x;
				const std::int32_t begin     = std::max( { left, 0, static_cast< std::int32_t >( std::min( one_end, other_end ) ) } );
				const std::int32_t end       = std::min( right, static_cast< std::int32_t >( std::ceil( std::max( one_end, other_end ) ) ) + 1 );

				for( std::int32_t x = begin; x < end; ++x ) {
					const float column = first_column + static_cast< float >( x ) * step_x;

					// its outline, and the filled picture over it.
					float shown = outline_opacity * opacity_at( outline, bracket.m_outline_column + column );

					if( bracket.m_placed )
						shown += ( 1.0f - shown ) * opacity_at( filled, bracket.m_filled_column + column );

					const float alpha = pictures.m_menu_opacity[ static_cast< std::size_t >( shown * 255.0f + 0.5f ) ];
					if( alpha > 0.0f )
						blend_colour( &image.m_pixels[ pixel_offset( x, y, image.m_width ) ], bracket.m_colour, alpha );
				}
			}
		}
	}

	void stock_crosshair_rects( float scale, rect_list_t& out ) noexcept {
		const float away = std::round( std::floor( stock_crosshair_pixels * 0.5f ) * scale );
		const float at[ 5 ][ 2 ]{ { 0.0f, 0.0f }, { -away, 0.0f }, { away, 0.0f }, { 0.0f, -away }, { 0.0f, away } };
		out.m_count = 0;

		for( std::uint32_t index = 0; index < std::size( at ); ++index )
			out.add( { at[ index ][ 0 ], at[ index ][ 1 ], 1.0f, 1.0f, 0xFFFFFFFFu, index } );
	}

	void rasterize_stock_indicator( float scale, image_t& image ) noexcept {
		if( !( scale > 0.0f ) )
			return;

		// drawn once: they are always the same.
		static const bracket_pictures_t pictures = draw_bracket_pictures( );
		rasterize_bracket( blue_bracket, pictures, scale, image );
		rasterize_bracket( orange_bracket, pictures, scale, image );
	}
}

#include "question.h"

#include "colour.h"
#include "film.h"
#include "letters.h"
#include "loading/instant_launch.h"

#include <algorithm>
#include <cmath>

namespace p2sr::splash {
	namespace {
		// the answers from the top. the one for runs is the default, as in the dialog.
		constexpr os::choice_t answers[ question_answers ]{ os::choice_t::second, os::choice_t::first };
		constexpr const char*  answer_texts[ question_answers ]{ game_restart::question_without,
		                                                         game_restart::question_with };

		// -- how it looks: the main menu's list (main_menu.rml, .menu-item.large in components.rcss) --

		// in the units of the client's UI, a 1080th of the window's height. they count from the window's lower left corner,
		// so the list stands on the floor whatever the window's shape is.
		constexpr float window_units{ 1080.0f };
		constexpr float least_unit{ 0.6f };  // in pixels: nothing gets too small to read
		constexpr float list_left{ 96.0f };

		constexpr float heading_size{ 54.0f };
		constexpr float heading_line{ 320.0f };
		constexpr float text_size{ 24.0f };
		constexpr float text_line{ 277.0f };
		constexpr float text_spacing{ 31.0f };

		constexpr float answer_size{ 35.0f };
		constexpr float answer_width{ 420.0f };
		constexpr float answer_height{ 54.0f };
		constexpr float answer_inside{ 20.0f };  // from its edge to its text
		constexpr float answer_line{ 38.0f };    // from its top to its text's line
		constexpr float answers_top{ 212.0f };

		constexpr rgba_t bright{ 0xF2, 0xF4, 0xF5 };
		constexpr rgba_t text_colour{ 0xDC, 0xE1, 0xE4 };
		constexpr rgba_t quiet_colour{ 0xC3, 0xCA, 0xCF };
		constexpr rgba_t picked_text{ 0x0F, 0x13, 0x16 };

		// the floor is bright: it gets dark to the left and below.
		constexpr float veil_strength{ 0.86f };
		constexpr float veil_width{ 1250.0f };
		constexpr float veil_height{ 640.0f };

		// the list is turned by 7 degrees and seen from 1800 units away.
		constexpr float turned_cos{ 0.992546f };
		constexpr float turned_sin{ 0.121869f };
		constexpr float seen_from{ 1800.0f };

		// -- how it moves, in seconds --

		constexpr float fade_seconds{ 0.25f };
		constexpr float pick_seconds{ 0.12f };
		constexpr float pressed_shown{ 0.88f };

		struct point_t {
			float m_x{ };
			float m_y{ };
		};

		struct box_t {
			float m_left{ };
			float m_top{ };
			float m_width{ };
			float m_height{ };

			bool holds( const point_t& point ) const noexcept {
				return point.m_x >= m_left && point.m_x < m_left + m_width && point.m_y >= m_top &&
				       point.m_y < m_top + m_height;
			}
		};

		// the list lies on a flat sheet that is turned around its left edge, as .tilt-menu is.
		class Sheet {
		public:
			Sheet( std::int32_t width, std::int32_t height ) noexcept
			    : m_unit( std::max( least_unit, static_cast< float >( height ) / window_units ) ),
			      m_middle{ static_cast< float >( width ) / 2.0f, static_cast< float >( height ) / 2.0f },
			      m_bottom( static_cast< float >( height ) ) {
			}

			float pixels( float units ) const noexcept {
				return units * m_unit;
			}

			// from the lower left corner's units to the sheet's pixels.
			box_t box( float left, float above, float width, float height ) const noexcept {
				return { pixels( left ), m_bottom - pixels( above ), pixels( width ), pixels( height ) };
			}

			box_t answer( std::size_t index ) const noexcept {
				const float above = answers_top - answer_height * static_cast< float >( index );
				return box( list_left - answer_inside, above, answer_width, answer_height );
			}

			// where a place on the sheet is in the window.
			point_t in_window( const point_t& at ) const noexcept {
				const float away  = pixels( seen_from );
				const float edge  = pixels( list_left );
				const float right = at.m_x - edge;
				const float scale = away / ( away + right * turned_sin );

				return { m_middle.m_x + ( edge + right * turned_cos - m_middle.m_x ) * scale,
				         m_middle.m_y + ( at.m_y - m_middle.m_y ) * scale };
			}

			// and the other way round.
			point_t on_sheet( const point_t& at ) const noexcept {
				const float away  = pixels( seen_from );
				const float edge  = pixels( list_left );
				const float from  = at.m_x - m_middle.m_x;
				const float right = away * ( from - ( edge - m_middle.m_x ) ) / ( away * turned_cos - from * turned_sin );
				const float scale = away / ( away + right * turned_sin );

				return { edge + right, m_middle.m_y + ( at.m_y - m_middle.m_y ) / scale };
			}

		private:
			float   m_unit;  // in pixels
			point_t m_middle;
			float   m_bottom;
		};

		std::uint8_t* pixel_at( image_t& image, std::int32_t x, std::int32_t y ) noexcept {
			return &image.m_pixels[ ( static_cast< std::size_t >( y ) * image.m_width + x ) * 4 ];
		}

		image_t make_image( std::int32_t width, std::int32_t height ) {
			image_t image{ };
			image.m_width  = width;
			image.m_height = height;
			image.m_pixels.resize( static_cast< std::size_t >( width ) * height * 4 );

			return image;
		}

		// a colour over a pixel, as much of it as share says.
		void lay_colour( std::uint8_t* pixel, const rgba_t& colour, float share ) noexcept {
			const std::uint8_t channels[]{ colour.m_r, colour.m_g, colour.m_b, 255 };
			for( std::size_t channel = 0; channel < 4; ++channel ) {
				const float below = static_cast< float >( pixel[ channel ] ) * ( 1.0f - share );
				pixel[ channel ]  = static_cast< std::uint8_t >( std::lround( channels[ channel ] * share + below ) );
			}
		}

		// what is written or filled on the sheet, flat. an empty rim keeps its edges soft once it is turned.
		class Flat {
		public:
			explicit Flat( const box_t& box )
			    : m_left( static_cast< std::int32_t >( std::floor( box.m_left ) ) - rim ),
			      m_top( static_cast< std::int32_t >( std::floor( box.m_top ) ) - rim ),
			      m_image( make_image( static_cast< std::int32_t >( std::ceil( box.m_width ) ) + 2 * rim + 1,
			                           static_cast< std::int32_t >( std::ceil( box.m_height ) ) + 2 * rim + 1 ) ) {
			}

			void fill( const box_t& box, const rgba_t& colour ) {
				for( std::int32_t y = 0; y < m_image.m_height; ++y ) {
					for( std::int32_t x = 0; x < m_image.m_width; ++x ) {
						const point_t middle{ static_cast< float >( x + m_left ) + 0.5f, static_cast< float >( y + m_top ) + 0.5f };
						if( box.holds( middle ) )
							lay_colour( pixel_at( m_image, x, y ), colour, 1.0f );
					}
				}
			}

			void write( Font& font, const std::string& text, float left, float line, const rgba_t& colour ) {
				image_t letters = make_image( m_image.m_width, m_image.m_height );
				font.write( text, left - static_cast< float >( m_left ), static_cast< std::int32_t >( std::lround( line ) ) - m_top,
				            letters );

				for( std::size_t pixel = 0; pixel < letters.m_pixels.size( ); pixel += 4 ) {
					if( letters.m_pixels[ pixel + 3 ] != 0 )
						lay_colour( &m_image.m_pixels[ pixel ], colour, static_cast< float >( letters.m_pixels[ pixel + 3 ] ) / 255.0f );
				}
			}

			// lays it into a picture of the window, turned. left and top: that picture's corner in the window.
			void turn_into( const Sheet& sheet, image_t& picture, std::int32_t left, std::int32_t top ) {
				for( std::int32_t y = 0; y < picture.m_height; ++y ) {
					for( std::int32_t x = 0; x < picture.m_width; ++x ) {
						const point_t at = sheet.on_sheet( { static_cast< float >( x + left ) + 0.5f, static_cast< float >( y + top ) + 0.5f } );
						lay_mixed( pixel_at( picture, x, y ), at.m_x - static_cast< float >( m_left ) - 0.5f,
						           at.m_y - static_cast< float >( m_top ) - 0.5f );
					}
				}
			}

			// the picture of the window that has all of it.
			layer_t turned( const Sheet& sheet ) {
				const float   far_x  = static_cast< float >( m_left + m_image.m_width );
				const float   far_y  = static_cast< float >( m_top + m_image.m_height );
				const point_t near_  = sheet.in_window( { static_cast< float >( m_left ), static_cast< float >( m_top ) } );
				const point_t across = sheet.in_window( { far_x, static_cast< float >( m_top ) } );
				const point_t down   = sheet.in_window( { static_cast< float >( m_left ), far_y } );
				const point_t far_   = sheet.in_window( { far_x, far_y } );

				layer_t layer{ };
				layer.m_left = static_cast< std::int32_t >( std::floor( std::min( near_.m_x, down.m_x ) ) );
				layer.m_top  = static_cast< std::int32_t >( std::floor( std::min( near_.m_y, across.m_y ) ) );

				const float right  = std::max( across.m_x, far_.m_x );
				const float bottom = std::max( down.m_y, far_.m_y );
				layer.m_image      = make_image( static_cast< std::int32_t >( std::ceil( right ) ) - layer.m_left,
				                                 static_cast< std::int32_t >( std::ceil( bottom ) ) - layer.m_top );
				turn_into( sheet, layer.m_image, layer.m_left, layer.m_top );

				return layer;
			}

		private:
			static constexpr std::int32_t rim{ 2 };

			// lays the mix of the four pixels around a place over another one.
			void lay_mixed( std::uint8_t* pixel, float x, float y ) {
				const auto left = static_cast< std::int32_t >( std::floor( x ) );
				const auto top  = static_cast< std::int32_t >( std::floor( y ) );
				if( left < 0 || top < 0 || left + 1 >= m_image.m_width || top + 1 >= m_image.m_height )
					return;

				const float               right = x - static_cast< float >( left );
				const float               down  = y - static_cast< float >( top );
				const std::uint8_t* const upper = pixel_at( m_image, left, top );
				const std::uint8_t* const lower = pixel_at( m_image, left, top + 1 );

				float mixed[ 4 ];
				for( std::size_t channel = 0; channel < 4; ++channel ) {
					const float above = upper[ channel ] * ( 1.0f - right ) + upper[ channel + 4 ] * right;
					const float below = lower[ channel ] * ( 1.0f - right ) + lower[ channel + 4 ] * right;
					mixed[ channel ]  = above * ( 1.0f - down ) + below * down;
				}

				const float left_through = 1.0f - mixed[ 3 ] / 255.0f;
				for( std::size_t channel = 0; channel < 4; ++channel )
					pixel[ channel ] = static_cast< std::uint8_t >( std::lround( mixed[ channel ] + pixel[ channel ] * left_through ) );
			}

			std::int32_t m_left;
			std::int32_t m_top;
			image_t      m_image;
		};

		void darken( image_t& picture, const Sheet& sheet ) {
			for( std::int32_t y = 0; y < picture.m_height; ++y ) {
				const float above = static_cast< float >( picture.m_height - y ) / sheet.pixels( veil_height );
				const float row   = veil_strength * softly( 1.5f - 1.5f * above );

				for( std::int32_t x = 0; x < picture.m_width; ++x ) {
					const float across = static_cast< float >( x ) / sheet.pixels( veil_width );
					const float dark   = row * softly( 1.3f - 1.3f * across );

					pixel_at( picture, x, y )[ 3 ] = static_cast< std::uint8_t >( std::lround( dark * 255.0f ) );
				}
			}
		}

		// a text's first line, and what comes after what ends it.
		std::string first_part( const std::string& text, const char* end, std::string& rest ) {
			const std::size_t at = text.find( end );
			rest                 = at == std::string::npos ? std::string{ } : text.substr( at + 1 );

			return text.substr( 0, at );
		}

		void move_to( float& value, float target, float step ) noexcept {
			value = value < target ? std::min( target, value + step ) : std::max( target, value - step );
		}
	}

	double held_start( double start, double now ) noexcept {
		constexpr double played = static_cast< double >( question_picture ) / pictures_per_second;
		return std::max( start, now - played );
	}

	std::vector< layer_t > draw_question( const std::string& fonts, std::int32_t width, std::int32_t height ) {
		const Sheet sheet{ width, height };
		const auto  pixels = [ &sheet ]( float units ) {
            return static_cast< std::int32_t >( std::lround( sheet.pixels( units ) ) );
		};

		Font heading{ fonts + "/BarlowCondensed-SemiBold.ttf", pixels( heading_size ) };
		Font text{ fonts + "/BarlowCondensed-Medium.ttf", pixels( text_size ) };
		Font answer{ fonts + "/BarlowCondensed-Medium.ttf", pixels( answer_size ) };
		if( !heading.opened( ) || !text.opened( ) || !answer.opened( ) )
			return { };

		// -- what never changes --

		constexpr float room{ 1100.0f };
		const box_t     all  = sheet.box( list_left - answer_inside, heading_line + heading_size, room, heading_line + heading_size );
		const float     left = sheet.pixels( list_left );
		const auto      line = [ &sheet ]( float above ) { return sheet.box( 0.0f, above, 0.0f, 0.0f ).m_top; };

		Flat list{ all };
		list.write( heading, game_restart::question_heading, left, line( heading_line ), bright );

		std::string second;
		std::string first = first_part( game_restart::question_text, ". ", second ) + ".";
		list.write( text, first, left, line( text_line ), quiet_colour );
		list.write( text, second.substr( 1 ), left, line( text_line - text_spacing ), quiet_colour );

		std::string note;
		for( std::size_t index = 0; index < question_answers; ++index ) {
			const float top = sheet.answer( index ).m_top;
			list.write( answer, first_part( answer_texts[ index ], "\n", note ), left, top + sheet.pixels( answer_line ), text_colour );
		}

		std::vector< layer_t > layers( question_layers );
		layers[ 0 ].m_image = make_image( width, height );
		darken( layers[ 0 ].m_image, sheet );
		list.turn_into( sheet, layers[ 0 ].m_image, 0, 0 );

		// -- each answer as the picked one --

		for( std::size_t index = 0; index < question_answers; ++index ) {
			const box_t box = sheet.answer( index );
			Flat        picked{ box };
			picked.fill( box, bright );
			picked.write( answer, first_part( answer_texts[ index ], "\n", note ), left, box.m_top + sheet.pixels( answer_line ), picked_text );

			layers[ 1 + index ] = picked.turned( sheet );
		}

		return layers;
	}

	// -- the player --

	void Question::set_size( std::int32_t width, std::int32_t height ) noexcept {
		m_width  = width;
		m_height = height;
	}

	std::size_t Question::answer_at( std::int32_t x, std::int32_t y ) const noexcept {
		const Sheet   sheet{ m_width, m_height };
		const point_t at = sheet.on_sheet( { static_cast< float >( x ) + 0.5f, static_cast< float >( y ) + 0.5f } );

		std::size_t index = 0;
		while( index < question_answers && !sheet.answer( index ).holds( at ) )
			++index;

		return index;
	}

	question_sound_t Question::point( std::int32_t x, std::int32_t y ) noexcept {
		const std::size_t index = answer_at( x, y );
		if( !open( ) || index == no_answer || index == m_focus )
			return question_sound_t::none;

		m_focus = index;
		return question_sound_t::focus;
	}

	question_sound_t Question::press( std::int32_t x, std::int32_t y ) noexcept {
		const question_sound_t sound = point( x, y );
		m_pressed                    = open( ) ? answer_at( x, y ) : no_answer;

		return sound;
	}

	question_sound_t Question::release( std::int32_t x, std::int32_t y ) noexcept {
		const std::size_t pressed = m_pressed;
		m_pressed                 = no_answer;

		return pressed != no_answer && pressed == answer_at( x, y ) ? pick( pressed ) : question_sound_t::none;
	}

	question_sound_t Question::key( question_key_t key ) noexcept {
		if( !open( ) )
			return question_sound_t::none;

		if( key == question_key_t::enter )
			return pick( m_focus );

		// what closing the dialog does: a game for runs.
		if( key == question_key_t::escape )
			return pick( 0 );

		const std::size_t next = key == question_key_t::up ? 0 : question_answers - 1;
		if( next == m_focus )
			return question_sound_t::none;

		m_focus = next;
		return question_sound_t::focus;
	}

	question_sound_t Question::pick( std::size_t answer ) noexcept {
		if( !open( ) )
			return question_sound_t::none;

		m_focus    = answer;
		m_answer   = answers[ answer ];
		m_answered = true;

		return question_sound_t::accept;
	}

	// -- how it moves --

	void Question::step( float seconds ) noexcept {
		move_to( m_shown, open( ) ? 1.0f : 0.0f, seconds / fade_seconds );

		for( std::size_t index = 0; index < question_answers; ++index )
			move_to( m_picked[ index ], index == m_focus ? 1.0f : 0.0f, seconds / pick_seconds );
	}

	float Question::shown( std::size_t layer ) const noexcept {
		const float all = softly( m_shown );
		if( layer == 0 )
			return all;

		const float pressed = m_pressed == layer - 1 ? pressed_shown : 1.0f;
		return all * softly( m_picked[ layer - 1 ] ) * pressed;
	}
}

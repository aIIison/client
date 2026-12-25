#include "text_hit.h"

#include <RmlUi/Core.h>

#include <limits>
#include <vector>

namespace p2sr {
	namespace {
		// a byte inside a UTF-8 character, not its first.
		bool continuation( char byte ) noexcept {
			return ( static_cast< unsigned char >( byte ) & 0xC0 ) == 0x80;
		}

		// the best line so far: how far it is from the point (rows first,
		// then columns) and the offset it gives.
		struct hit_t {
			float m_distance{ ( std::numeric_limits< float >::max )( ) };
			int   m_offset{ };
		};

		// a row's distance weighs this much more than a column's.
		constexpr float row_weight{ 100000.0f };

		// how far value is outside low to high; 0 inside.
		float outside( float value, float low, float high ) noexcept {
			if( value < low )
				return low - value;

			return value > high ? value - high : 0.0f;
		}

		// the width of a line's first length bytes.
		float width_to( Rml::ElementText& text, const Rml::String& line, std::size_t length ) {
			const Rml::StringView start( line.data( ), line.data( ) + length );
			return static_cast< float >( Rml::ElementUtilities::GetStringWidth( &text, start ) );
		}

		// the character boundary in line nearest x, a distance from its start.
		std::size_t boundary_at( Rml::ElementText& text, const Rml::String& line, float x ) {
			// where the caret can stand: before each character and at the end.
			std::vector< std::size_t > boundaries;

			for( std::size_t at = 0; at <= line.size( ); ++at ) {
				if( at == line.size( ) || !continuation( line[ at ] ) )
					boundaries.push_back( at );
			}

			// the first boundary at or past x, then whichever of it and the one before is nearer.
			std::size_t low{ };
			std::size_t high = boundaries.size( ) - 1;
			while( low < high ) {
				const std::size_t middle = ( low + high ) / 2;
				if( width_to( text, line, boundaries[ middle ] ) < x )
					low = middle + 1;
				else
					high = middle;
			}

			// nothing is before the first.
			if( low == 0 )
				return boundaries[ low ];

			const float before = x - width_to( text, line, boundaries[ low - 1 ] );
			const float after  = width_to( text, line, boundaries[ low ] ) - x;
			if( before < after )
				--low;

			return boundaries[ low ];
		}

		// a text's lines: the one nearest point goes into best. base counts the
		// bytes before this text.
		void visit_lines( Rml::ElementText& text, Rml::Vector2f point, int base, hit_t& best ) {
			const Rml::String&      value = text.GetText( );
			const Rml::FontMetrics& metrics =
			    Rml::GetFontEngineInterface( )->GetFontMetrics( text.GetFontFaceHandle( ) );
			const Rml::Vector2f origin = text.GetAbsoluteOffset( );
			std::size_t         cursor{ };

			for( const Rml::ElementText::Line& line : text.GetLines( ) ) {
				// where the line's text starts in the element's: lines
				// follow each other, give or take a dropped space.
				const std::size_t start = value.find( line.text, cursor );
				if( start != Rml::String::npos )
					cursor = start;

				// how far is the line from the point?
				const Rml::Vector2f baseline = origin + line.position;
				const float         right    = baseline.x + static_cast< float >( line.width );
				const float         rows     = outside( point.y, baseline.y - metrics.ascent, baseline.y + metrics.descent );
				const float         columns  = outside( point.x, baseline.x, right );
				const float         distance = rows * row_weight + columns;

				if( distance < best.m_distance ) {
					const std::size_t boundary = boundary_at( text, line.text, point.x - baseline.x );
					best.m_distance            = distance;
					best.m_offset              = base + static_cast< int >( cursor + boundary );
				}

				cursor += line.text.size( );
			}
		}

		// every text inside element, in order: base counts the bytes before
		// the one looked at.
		void visit_texts( Rml::Element* element, Rml::Vector2f point, int& base, hit_t& best ) {
			for( int index = 0; index < element->GetNumChildren( ); ++index ) {
				Rml::Element* child = element->GetChild( index );

				// an element: the text inside it.
				if( child->GetTagName( ) != "#text" ) {
					visit_texts( child, point, base, best );
					continue;
				}

				// the next one starts after all of this one.
				auto& text = *static_cast< Rml::ElementText* >( child );
				visit_lines( text, point, base, best );
				base += static_cast< int >( text.GetText( ).size( ) );
			}
		}
	}

	int text_offset_at( Rml::Element* element, Rml::Vector2f point ) {
		int   base{ };
		hit_t best{ };

		if( element )
			visit_texts( element, point, base, best );

		return best.m_offset;
	}
}

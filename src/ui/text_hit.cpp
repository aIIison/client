#include "text_hit.h"

#include "screen_input.h"

#include <RmlUi/Core.h>

#include <limits>
#include <vector>

namespace p2sr {
	namespace {
		bool mouse_event( Rml::EventId id ) noexcept {
			return id == Rml::EventId::Mousedown || id == Rml::EventId::Mousemove || id == Rml::EventId::Mouseup || id == Rml::EventId::Click || id == Rml::EventId::Dblclick;
		}

		bool continuation( char byte ) noexcept {
			return ( static_cast< unsigned char >( byte ) & 0xC0 ) == 0x80;
		}

		// the best line so far: how far it is from the point (rows first,
		// then columns) and the offset it gives.
		struct hit_t {
			float m_distance{ ( std::numeric_limits< float >::max )( ) };
			int   m_offset{ };
		};

		float outside( float value, float low, float high ) noexcept {
			return value < low ? low - value : value > high ? value - high
			                                                : 0.0f;
		}

		// the character boundary in line nearest x, a distance from its start.
		std::size_t boundary_at( Rml::ElementText& text, const Rml::String& line, float x ) {
			std::vector< std::size_t > boundaries;
			for( std::size_t at = 0; at <= line.size( ); ++at ) {
				if( at == line.size( ) || !continuation( line[ at ] ) )
					boundaries.push_back( at );
			}
			const auto width = [ & ]( std::size_t index ) {
				return static_cast< float >( Rml::ElementUtilities::GetStringWidth( &text, Rml::StringView( line.data( ), line.data( ) + boundaries[ index ] ) ) );
			};

			// the first boundary at or past x, then whichever of it and the one before is nearer.
			std::size_t low{ };
			std::size_t high = boundaries.size( ) - 1;
			while( low < high ) {
				const std::size_t middle = ( low + high ) / 2;
				if( width( middle ) < x )
					low = middle + 1;
				else
					high = middle;
			}
			if( low > 0 && x - width( low - 1 ) < width( low ) - x )
				--low;

			return boundaries[ low ];
		}

		// every text inside element, in order: base counts the bytes before
		// the one looked at.
		void visit_texts( Rml::Element* element, Rml::Vector2f point, int& base, hit_t& best ) {
			for( int index = 0; index < element->GetNumChildren( ); ++index ) {
				Rml::Element* child = element->GetChild( index );
				if( child->GetTagName( ) != "#text" ) {
					visit_texts( child, point, base, best );
					continue;
				}

				auto&                   text    = *static_cast< Rml::ElementText* >( child );
				const Rml::String&      value   = text.GetText( );
				const Rml::FontMetrics& metrics = Rml::GetFontEngineInterface( )->GetFontMetrics( text.GetFontFaceHandle( ) );
				const Rml::Vector2f     origin  = text.GetAbsoluteOffset( );
				std::size_t             cursor{ };
				for( const Rml::ElementText::Line& line : text.GetLines( ) ) {
					// where the line's text starts in the element's: lines
					// follow each other, give or take a dropped space.
					const std::size_t start = value.find( line.text, cursor );
					cursor                  = start == Rml::String::npos ? cursor : start;

					const Rml::Vector2f baseline = origin + line.position;
					const float         rows     = outside( point.y, baseline.y - metrics.ascent, baseline.y + metrics.descent );
					const float         columns  = outside( point.x, baseline.x, baseline.x + static_cast< float >( line.width ) );
					const float         distance = rows * 100000.0f + columns;
					if( distance < best.m_distance ) {
						best.m_distance = distance;
						best.m_offset   = base + static_cast< int >( cursor + boundary_at( text, line.text, point.x - baseline.x ) );
					}
					cursor += line.text.size( );
				}
				base += static_cast< int >( value.size( ) );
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

	Rml::EventPtr TextHitEvents::InstanceEvent( Rml::Element* target, Rml::EventId id, const Rml::String& type, const Rml::Dictionary& parameters, bool interruptible ) {
		Rml::Element* hit = mouse_event( id ) ? target : nullptr;
		while( hit && !hit->HasAttribute( ui_text_hit::attribute ) )
			hit = hit->GetParentNode( );
		if( !hit )
			return Rml::EventPtr( new Rml::Event( target, id, type, parameters, interruptible ) );

		Rml::Dictionary     with_offset{ parameters };
		const Rml::Vector2f point{ with_offset[ "mouse_x" ].Get< float >( ), with_offset[ "mouse_y" ].Get< float >( ) };
		with_offset[ ui_text_hit::parameter ] = text_offset_at( hit, point );
		return Rml::EventPtr( new Rml::Event( target, id, type, with_offset, interruptible ) );
	}

	void TextHitEvents::ReleaseEvent( Rml::Event* event ) {
		delete event;
	}
}

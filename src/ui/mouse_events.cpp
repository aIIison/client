#include "mouse_events.h"

#include "screen_input.h"
#include "elements/text_hit.h"

#include <RmlUi/Core.h>

#include <algorithm>

namespace p2sr {
	namespace {
		bool mouse_event( Rml::EventId id ) noexcept {
			switch( id ) {
			case Rml::EventId::Mousedown:
			case Rml::EventId::Mousemove:
			case Rml::EventId::Mouseup:
			case Rml::EventId::Click:
			case Rml::EventId::Dblclick:
				return true;
			default:
				return false;
			}
		}

		bool drag_event( Rml::EventId id ) noexcept {
			return id == Rml::EventId::Dragstart || id == Rml::EventId::Drag || id == Rml::EventId::Dragend;
		}

		// the nearest element around target, itself included, that carries attribute.
		Rml::Element* carrying( Rml::Element* target, const char* attribute ) {
			Rml::Element* element = target;
			while( element && !element->HasAttribute( attribute ) )
				element = element->GetParentNode( );

			return element;
		}

		// how far along a length that starts at from the point at is, from 0 to 1.
		float share_of( float at, float from, float length ) noexcept {
			return length > 0.0f ? std::clamp( ( at - from ) / length, 0.0f, 1.0f ) : 0.0f;
		}
	}

	Rml::EventPtr MouseEvents::InstanceEvent( Rml::Element* target, Rml::EventId id, const Rml::String& type,
	                                          const Rml::Dictionary& parameters, bool interruptible ) {
		// which of the attributes does the target sit under?
		const bool    mouse     = mouse_event( id );
		const bool    has_place = mouse || drag_event( id );
		Rml::Element* text      = mouse ? carrying( target, ui_text_hit::attribute ) : nullptr;
		Rml::Element* sized     = mouse ? carrying( target, ui_screen_size::attribute ) : nullptr;
		Rml::Element* area      = has_place ? carrying( target, ui_pointer_fraction::attribute ) : nullptr;

		// none: the event stays as RmlUi makes it.
		if( !text && !sized && !area )
			return Rml::EventPtr( new Rml::Event( target, id, type, parameters, interruptible ) );

		Rml::Dictionary with{ parameters };

		// where in the text the mouse is.
		if( text ) {
			const Rml::Vector2f point{ with[ "mouse_x" ].Get< float >( ), with[ "mouse_y" ].Get< float >( ) };
			with[ ui_text_hit::parameter ] = text_offset_at( text, point );
		}

		// where across the area it is: its padding box, where the area's picture is drawn.
		if( area ) {
			const Rml::Vector2f origin = area->GetAbsoluteOffset( Rml::BoxArea::Padding );
			const Rml::Vector2f size   = area->GetBox( ).GetSize( Rml::BoxArea::Padding );

			with[ ui_pointer_fraction::x ] = share_of( with[ "mouse_x" ].Get< float >( ), origin.x, size.x );
			with[ ui_pointer_fraction::y ] = share_of( with[ "mouse_y" ].Get< float >( ), origin.y, size.y );
		}

		// how big the screen is.
		if( Rml::Context* screen = sized ? target->GetContext( ) : nullptr ) {
			with[ ui_screen_size::height ] = static_cast< float >( screen->GetDimensions( ).y );
			with[ ui_screen_size::dp ]     = screen->GetDensityIndependentPixelRatio( );
		}

		return Rml::EventPtr( new Rml::Event( target, id, type, with, interruptible ) );
	}

	void MouseEvents::ReleaseEvent( Rml::Event* event ) {
		delete event;
	}
}

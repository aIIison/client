#include "mouse_events.h"

#include "screen_input.h"
#include "elements/text_hit.h"

#include <RmlUi/Core.h>

#include <algorithm>

namespace p2sr {
	namespace {
		bool mouse_event( Rml::EventId id ) noexcept {
			return id == Rml::EventId::Mousedown || id == Rml::EventId::Mousemove || id == Rml::EventId::Mouseup ||
			       id == Rml::EventId::Click || id == Rml::EventId::Dblclick;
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
	}

	Rml::EventPtr MouseEvents::InstanceEvent( Rml::Element* target, Rml::EventId id, const Rml::String& type,
	                                          const Rml::Dictionary& parameters, bool interruptible ) {
		const bool    mouse = mouse_event( id );
		Rml::Element* hit   = mouse ? carrying( target, ui_text_hit::attribute ) : nullptr;
		Rml::Context* sized = mouse && carrying( target, ui_screen_size::attribute ) ? target->GetContext( ) : nullptr;

		Rml::Element* area = mouse || drag_event( id ) ? carrying( target, ui_pointer_fraction::attribute ) : nullptr;
		if( !hit && !sized && !area )
			return Rml::EventPtr( new Rml::Event( target, id, type, parameters, interruptible ) );

		Rml::Dictionary with{ parameters };

		if( hit ) {
			const Rml::Vector2f point{ with[ "mouse_x" ].Get< float >( ), with[ "mouse_y" ].Get< float >( ) };
			with[ ui_text_hit::parameter ] = text_offset_at( hit, point );
		}

		if( area ) {
			// the padding box, where the area's picture is drawn.
			const Rml::Vector2f origin = area->GetAbsoluteOffset( Rml::BoxArea::Padding );
			const Rml::Vector2f size   = area->GetBox( ).GetSize( Rml::BoxArea::Padding );
			const auto          across = [ & ]( float at, float from, float length ) {
                return length > 0.0f ? std::clamp( ( at - from ) / length, 0.0f, 1.0f ) : 0.0f;
			};

			with[ ui_pointer_fraction::x ] = across( with[ "mouse_x" ].Get< float >( ), origin.x, size.x );
			with[ ui_pointer_fraction::y ] = across( with[ "mouse_y" ].Get< float >( ), origin.y, size.y );
		}

		if( sized ) {
			with[ ui_screen_size::height ] = static_cast< float >( sized->GetDimensions( ).y );
			with[ ui_screen_size::dp ]     = sized->GetDensityIndependentPixelRatio( );
		}

		return Rml::EventPtr( new Rml::Event( target, id, type, with, interruptible ) );
	}

	void MouseEvents::ReleaseEvent( Rml::Event* event ) {
		delete event;
	}
}

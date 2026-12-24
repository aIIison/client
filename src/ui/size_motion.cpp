#include "size_motion.h"

#include <RmlUi/Core/Core.h>
#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/ElementDocument.h>

#include <algorithm>

namespace p2sr {
	namespace {
		const Rml::String glide_class{ "glide" };
		const Rml::String gliding_class{ "gliding" };

		// a smaller change than this in one frame, besides what opens or closes in the box, isn't a jump: a tween
		// inside the box moves it along.
		constexpr float jump_px{ 4.0f };
	}

	void SizeMotion::start( steady_fn_t steady, void* context ) {
		m_steady  = steady;
		m_context = context;
		Rml::RegisterPlugin( this );
	}

	int SizeMotion::GetEventClasses( ) {
		return EVT_BASIC | EVT_ELEMENT;
	}

	void SizeMotion::OnShutdown( ) {
		m_glides.clear( );
	}

	void SizeMotion::OnElementCreate( Rml::Element* element ) {
		if( !element->IsClassSet( glide_class ) )
			return;

		glide_t glide{ };
		glide.m_element = element->GetObserverPtr( );
		m_glides.push_back( std::move( glide ) );
	}

	void SizeMotion::release( ) {
		if( !m_moving )
			return;

		for( glide_t& glide : m_glides ) {
			if( glide.m_element )
				glide.m_held.restore( *glide.m_element.get( ) );
		}
	}

	bool SizeMotion::update( ) {
		const auto gone = []( const glide_t& glide ) { return !glide.m_element; };
		m_glides.erase( std::remove_if( m_glides.begin( ), m_glides.end( ), gone ), m_glides.end( ) );

		m_moving = false;
		for( glide_t& glide : m_glides ) {
			follow( glide );
			m_moving = m_moving || glide.moving( );
		}

		return m_moving;
	}

	void SizeMotion::go( LengthMotion& length, float natural, const FoldMotion::moved_t& folds ) {
		const float change = natural - length.to( );
		const bool  moved  = change <= folds.m_opened + jump_px && change >= folds.m_closed - jump_px;

		if( moved )
			length.aim( natural );
		else
			length.go( natural );

		length.advance( );
	}

	void SizeMotion::follow( glide_t& glide ) {
		Rml::Element&       element = *glide.m_element.get( );
		const Rml::Vector2f natural = element.GetBox( ).GetSize( Rml::BoxArea::Border );

		// not seen until now: whatever size it has is its size.
		const bool seen = element.IsVisible( true ) && m_steady( m_context, element.GetOwnerDocument( ) );
		if( !seen || !glide.m_known ) {
			glide.m_known = seen;
			glide.m_width.stay( natural.x );
			glide.m_height.stay( natural.y );
		}
		else {
			go( glide.m_width, natural.x, m_folds.moved_in( element, true ) );
			go( glide.m_height, natural.y, m_folds.moved_in( element, false ) );
		}

		element.SetClass( gliding_class, glide.moving( ) );
		if( !glide.moving( ) )
			return;

		glide.m_held.set( element, Rml::PropertyId::BoxSizing, Rml::Property( Rml::Style::BoxSizing::BorderBox ) );

		// a length that stays is left to the layout.
		if( glide.m_width.moving( ) )
			glide.m_held.set( element, Rml::PropertyId::Width, Rml::Property( glide.m_width.shown( ), Rml::Unit::PX ) );

		if( glide.m_height.moving( ) )
			glide.m_held.set( element, Rml::PropertyId::Height,
			                  Rml::Property( glide.m_height.shown( ), Rml::Unit::PX ) );
	}
}

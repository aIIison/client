#include "size_motion.h"

#include <RmlUi/Core/Core.h>
#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/ElementDocument.h>

#include <algorithm>
#include <cmath>

namespace p2sr {
	namespace {
		const Rml::String glide_class{ "glide" };
		const Rml::String gliding_class{ "gliding" };

		// a smaller change than this in one frame, besides what opens or closes in the box, isn't a jump: a tween
		// inside the box moves it along.
		constexpr float jump_px{ 4.0f };

		// a length on its way is in whole pixels.
		float pixels( const LengthMotion& length ) {
			return length.moving( ) ? std::round( length.shown( ) ) : length.shown( );
		}

		unsigned layouts( const Rml::Element& element ) {
			const Rml::ElementDocument* const document = element.GetOwnerDocument( );
			return document ? document->P2srLayouts( ) : 0;
		}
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
			if( m_folds.stepped( ) )
				let_go( glide );
			else if( glide.m_holding && glide.m_element )
				glide.m_layouts = layouts( *glide.m_element.get( ) );
		}
	}

	bool SizeMotion::content_changed( ) {
		if( !m_moving )
			return false;

		bool changed{ };

		for( glide_t& glide : m_glides ) {
			if( glide.m_holding && glide.m_element && layouts( *glide.m_element.get( ) ) != glide.m_layouts )
				changed = let_go( glide ) || changed;
		}

		return changed;
	}

	bool SizeMotion::update( ) {
		const auto gone = []( const glide_t& glide ) { return !glide.m_element; };
		m_glides.erase( std::remove_if( m_glides.begin( ), m_glides.end( ), gone ), m_glides.end( ) );

		m_moving = false;
		bool changed{ };

		for( glide_t& glide : m_glides ) {
			changed  = follow( glide ) || changed;
			m_moving = m_moving || glide.moving( );
		}

		return changed;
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

	bool SizeMotion::follow( glide_t& glide ) {
		Rml::Element& element = *glide.m_element.get( );

		// one that holds a size has nothing new in it, so it still goes to the same one.
		const Rml::Vector2f natural = glide.m_holding ? Rml::Vector2f{ glide.m_width.to( ), glide.m_height.to( ) }
		                                              : element.GetBox( ).GetSize( Rml::BoxArea::Border );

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
		return glide.moving( ) ? hold( glide ) : let_go( glide );
	}

	bool SizeMotion::hold( glide_t& glide ) {
		// both lengths, also one that stays as it is: with one left to the layout it takes several times as long.
		const Rml::Vector2f size{ pixels( glide.m_width ), pixels( glide.m_height ) };

		// a new size means a new layout, so there is one for each pixel, however high the frame rate.
		if( glide.m_holding && size == glide.m_given )
			return false;

		let_go( glide );

		Rml::Element& element = *glide.m_element.get( );
		glide.m_held.set( element, Rml::PropertyId::BoxSizing, Rml::Property( Rml::Style::BoxSizing::BorderBox ) );
		glide.m_held.set( element, Rml::PropertyId::Width, Rml::Property( size.x, Rml::Unit::PX ) );
		glide.m_held.set( element, Rml::PropertyId::Height, Rml::Property( size.y, Rml::Unit::PX ) );

		glide.m_holding = true;
		glide.m_given   = size;
		return true;
	}

	bool SizeMotion::let_go( glide_t& glide ) {
		if( !glide.m_holding || !glide.m_element )
			return false;

		glide.m_held.restore( *glide.m_element.get( ) );
		glide.m_holding = false;
		return true;
	}
}

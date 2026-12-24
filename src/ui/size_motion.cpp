#include "size_motion.h"

#include "fold_motion.h"

#include <RmlUi/Core/Core.h>
#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/ElementDocument.h>
#include <RmlUi/Core/SystemInterface.h>
#include <RmlUi/Core/Tween.h>

#include <algorithm>
#include <cmath>

namespace p2sr {
	namespace {
		const Rml::String glide_class{ "glide" };
		const Rml::String gliding_class{ "gliding" };

		// as long as a fold takes (fold_motion.cpp).
		constexpr double glide_seconds{ 0.2 };
		const Rml::Tween glide_tween{ Rml::Tween::Quadratic, Rml::Tween::Out };

		// a smaller change than this in one frame isn't a jump: a tween inside the box moves it along.
		constexpr float jump_px{ 4.0f };

		// two lengths closer than this are the same.
		constexpr float settled_px{ 0.5f };

		float difference( Rml::Vector2f a, Rml::Vector2f b ) {
			return std::max( std::fabs( a.x - b.x ), std::fabs( a.y - b.y ) );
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
			if( glide.m_element && glide.m_moving )
				glide.m_held.restore( *glide.m_element.get( ) );
		}
	}

	bool SizeMotion::update( ) {
		const double now = Rml::GetSystemInterface( )->GetElapsedTime( );

		const auto gone = []( const glide_t& glide ) { return !glide.m_element; };
		m_glides.erase( std::remove_if( m_glides.begin( ), m_glides.end( ), gone ), m_glides.end( ) );

		m_moving = false;
		for( glide_t& glide : m_glides ) {
			follow( glide, now );
			m_moving = m_moving || glide.m_moving;
		}

		return m_moving;
	}

	void SizeMotion::follow( glide_t& glide, double now ) {
		Rml::Element& element = *glide.m_element.get( );

		// not seen: whatever size it has when it shows is its size.
		if( !element.IsVisible( true ) || !m_steady( m_context, element.GetOwnerDocument( ) ) ) {
			glide.m_known  = false;
			glide.m_moving = false;
			element.SetClass( gliding_class, false );
			return;
		}

		const Rml::Vector2f natural = element.GetBox( ).GetSize( Rml::BoxArea::Border );
		const bool          jumped  = difference( natural, glide.m_natural ) > jump_px && !m_folds.moving_in( element );

		if( jumped && glide.m_known ) {
			glide.m_from    = glide.m_shown;
			glide.m_started = now;
			glide.m_moving  = true;
		}

		glide.m_known   = true;
		glide.m_natural = natural;

		const float passed = std::min( static_cast< float >( ( now - glide.m_started ) / glide_seconds ), 1.0f );
		if( !glide.m_moving || passed >= 1.0f ) {
			glide.m_moving = false;
			glide.m_shown  = natural;
			element.SetClass( gliding_class, false );
			return;
		}

		element.SetClass( gliding_class, true );
		glide.m_shown = glide.m_from + ( natural - glide.m_from ) * glide_tween( passed );
		glide.m_held.set( element, Rml::PropertyId::BoxSizing, Rml::Property( Rml::Style::BoxSizing::BorderBox ) );

		// a length that stays is left to the layout.
		if( std::fabs( natural.x - glide.m_from.x ) > settled_px )
			glide.m_held.set( element, Rml::PropertyId::Width, Rml::Property( glide.m_shown.x, Rml::Unit::PX ) );

		if( std::fabs( natural.y - glide.m_from.y ) > settled_px )
			glide.m_held.set( element, Rml::PropertyId::Height, Rml::Property( glide.m_shown.y, Rml::Unit::PX ) );
	}
}

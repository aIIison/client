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
		const double now = Rml::GetSystemInterface( )->GetElapsedTime( );

		const auto gone = []( const glide_t& glide ) { return !glide.m_element; };
		m_glides.erase( std::remove_if( m_glides.begin( ), m_glides.end( ), gone ), m_glides.end( ) );

		m_moving = false;
		for( glide_t& glide : m_glides ) {
			follow( glide, now );
			m_moving = m_moving || glide.moving( );
		}

		return m_moving;
	}

	void SizeMotion::go( length_t& length, float natural, bool carried, double now ) {
		if( std::fabs( natural - length.m_natural ) > jump_px && !carried ) {
			length.m_from    = length.m_shown;
			length.m_started = now;
			length.m_moving  = true;
		}

		const float passed = static_cast< float >( ( now - length.m_started ) / glide_seconds );
		length.m_moving    = length.m_moving && passed < 1.0f;
		length.m_natural   = natural;
		length.m_shown     = natural;

		if( length.m_moving )
			length.m_shown = length.m_from + ( natural - length.m_from ) * glide_tween( passed );
	}

	void SizeMotion::follow( glide_t& glide, double now ) {
		Rml::Element&       element = *glide.m_element.get( );
		const Rml::Vector2f natural = element.GetBox( ).GetSize( Rml::BoxArea::Border );

		// not seen until now: whatever size it has is its size.
		const bool seen = element.IsVisible( true ) && m_steady( m_context, element.GetOwnerDocument( ) );
		if( !seen || !glide.m_known ) {
			glide.m_known  = seen;
			glide.m_width  = { natural.x, natural.x, natural.x };
			glide.m_height = { natural.y, natural.y, natural.y };
		}
		else {
			go( glide.m_width, natural.x, m_folds.moving_in( element, true ), now );
			go( glide.m_height, natural.y, m_folds.moving_in( element, false ), now );
		}

		element.SetClass( gliding_class, glide.moving( ) );
		if( !glide.moving( ) )
			return;

		glide.m_held.set( element, Rml::PropertyId::BoxSizing, Rml::Property( Rml::Style::BoxSizing::BorderBox ) );

		// a length that stays is left to the layout.
		if( glide.m_width.m_moving )
			glide.m_held.set( element, Rml::PropertyId::Width, Rml::Property( glide.m_width.m_shown, Rml::Unit::PX ) );

		if( glide.m_height.m_moving )
			glide.m_held.set( element, Rml::PropertyId::Height,
			                  Rml::Property( glide.m_height.m_shown, Rml::Unit::PX ) );
	}
}

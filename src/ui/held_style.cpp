#include "held_style.h"

#include <RmlUi/Core/Element.h>

#include <algorithm>

namespace p2sr {
	void HeldStyle::set( Rml::Element& element, Rml::PropertyId id, const Rml::Property& value ) {
		const auto same = [ id ]( const auto& own ) { return own.first == id; };

		if( std::none_of( m_own.begin( ), m_own.end( ), same ) ) {
			const Rml::PropertyMap& styled = element.GetLocalStyleProperties( );
			const auto              own    = styled.find( id );
			m_own.emplace_back( id, own != styled.end( ) ? std::optional{ own->second } : std::nullopt );
		}

		element.SetProperty( id, value );
	}

	void HeldStyle::restore( Rml::Element& element ) {
		for( const auto& [ id, own ] : m_own ) {
			if( own )
				element.SetProperty( id, *own );
			else
				element.RemoveProperty( id );
		}

		m_own.clear( );
	}
}

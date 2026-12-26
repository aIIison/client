#include "held_style.h"

#include <RmlUi/Core/Element.h>

#include <algorithm>

namespace p2sr {
	void HeldStyle::set( Rml::Element& element, Rml::PropertyId id, const Rml::Property& value ) {
		const auto same = [ id ]( const own_t& own ) { return own.m_id == id; };

		if( std::none_of( m_own.begin( ), m_own.end( ), same ) ) {
			const Rml::PropertyMap& styled = element.GetLocalStyleProperties( );
			const auto              own    = styled.find( id );
			const bool              set    = own != styled.end( );
			m_own.push_back( { id, set, set ? own->second : Rml::Property{ } } );
		}

		element.SetProperty( id, value );
	}

	void HeldStyle::restore( Rml::Element& element ) {
		for( const own_t& own : m_own ) {
			if( own.m_set )
				element.SetProperty( own.m_id, own.m_value );
			else
				element.RemoveProperty( own.m_id );
		}

		m_own.clear( );
	}
}

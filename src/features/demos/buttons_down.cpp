#include "buttons_down.h"

#include "text.h"

#include <algorithm>

namespace p2sr::demos {
	namespace {
		// whether a "-" command lets go of this "+" command.
		bool lets_go_of( std::string_view release, std::string_view press ) noexcept {
			const std::string_view released = release.substr( 1 );
			const std::string_view pressed  = press.substr( 1 );
			const bool             any_key  = released.find( ' ' ) == std::string_view::npos;

			return any_key ? pressed.substr( 0, pressed.find( ' ' ) ) == released : pressed == released;
		}
	}

	void ButtonsDown::ran( std::string_view command ) noexcept {
		const auto end   = m_down.begin( ) + static_cast< std::ptrdiff_t >( m_count );
		const auto first = m_down.begin( );

		if( command.front( ) == '-' ) {
			const auto kept = std::remove_if( first, end, [ command ]( const auto& press ) {
				return lets_go_of( command, press.data( ) );
			} );

			m_count = static_cast< std::size_t >( kept - first );
			return;
		}

		// the same key again changes nothing.
		if( std::any_of( first, end, [ command ]( const auto& press ) { return command == press.data( ); } ) )
			return;

		if( m_count == m_down.size( ) || command.size( ) >= max_name ) {
			m_more = true;
			return;
		}

		copy_text( m_down[ m_count++ ].data( ), max_name, command.data( ), command.size( ) );
	}

	std::string ButtonsDown::text( ) const {
		std::string text;

		for( std::size_t index = 0; index < m_count; ++index )
			text += ( index > 0 ? "; " : "" ) + std::string{ m_down[ index ].data( ) };

		if( m_more )
			text += text.empty( ) ? "unknown" : "; maybe more";

		return text.empty( ) ? "none" : text;
	}
}

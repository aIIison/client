#pragma once

#include "fixes_signatures.h"
#include "math_types.h"

#include <cstdint>
#include <cstring>

namespace p2sr {

	// typed read-only view over the small CViewSetup subset used by shadow
	// culling. the signatures supply the recovered field offsets; production
	// code uses the active game's, tests pass their own.
	class client_view_t {
	public:
		client_view_t( const void* view, const game::fixes_signatures_t* signatures = game::fixes( ) ) noexcept
		    : m_bytes{ static_cast< const std::uint8_t* >( view ) }, m_signatures{ signatures } {
		}

		explicit operator bool( ) const noexcept {
			return m_bytes != nullptr && m_signatures != nullptr;
		}

		vec3_t origin( ) const noexcept {
			return read< vec3_t >( m_signatures->view_origin );
		}

		vec3_t angles( ) const noexcept {
			return read< vec3_t >( m_signatures->view_angles );
		}

		float near_z( ) const noexcept {
			return read< float >( m_signatures->view_near_z );
		}

		float far_z( ) const noexcept {
			return read< float >( m_signatures->view_far_z );
		}

		float fov( ) const noexcept {
			return read< float >( m_signatures->view_fov );
		}

		float aspect_ratio( ) const noexcept {
			return read< float >( m_signatures->view_aspect_ratio );
		}

	private:
		template < typename value_t >
		value_t read( std::ptrdiff_t offset ) const noexcept {
			value_t value{ };
			if( m_bytes && m_signatures && offset >= 0 )
				std::memcpy( &value, m_bytes + offset, sizeof( value ) );
			return value;
		}

		const std::uint8_t*             m_bytes{ };
		const game::fixes_signatures_t* m_signatures{ };
	};

}

#include "frametime_uncap.h"

#include "console.h"

#include <iterator>

namespace p2sr {

	FrametimeUncap::~FrametimeUncap( ) {
		remove( );
	}

	bool FrametimeUncap::install( ) {
		remove( );

		const found_signature_t clamp = sdk::frametime_clamp.find( );
		if( !clamp )
			return false;

		// the skip goes over the start of the floor's load.
		const marked_code_t& load  = clamp.mark( 1 );
		const auto*          bytes = load.m_start.as< const std::uint8_t* >( );
		m_original.assign( bytes, bytes + load.m_size );
		m_skip.assign( std::begin( frametime_floor_skip ), std::end( frametime_floor_skip ) );
		m_site = load.m_start;

		// the two times around the limits.
		m_passed  = clamp.mark( 2 ).lead( ).as< const float* >( );
		m_counted = clamp.mark( 3 ).lead( ).as< const float* >( );

		return true;
	}

	void FrametimeUncap::remove( ) {
		m_patch.remove( );
		m_site    = { };
		m_passed  = nullptr;
		m_counted = nullptr;
	}

	bool FrametimeUncap::frame_times( float& passed, float& counted ) const noexcept {
		if( !m_passed || !m_counted )
			return false;

		passed  = *m_passed;
		counted = *m_counted;

		return true;
	}

	void FrametimeUncap::frame( bool loading ) {
		// does anything change this frame?
		const bool uncap = installed( ) && uncaps_frametime( m_enabled.load( std::memory_order_relaxed ), loading );
		if( uncap == m_patch.installed( ) )
			return;

		if( !uncap ) {
			m_patch.remove( );
			return;
		}

		// something else changed the bytes since install: the floor stays, and the fix stops trying rather than
		// asking the OS every frame.
		if( !m_patch.install( m_site.as< void* >( ), m_original, m_skip ) ) {
			m_site = { };
			console_print( "[p2sr] frametime_uncap: Host_AccumulateTime's frame time floor was changed by something "
			               "else; the engine's floor stays\n" );
		}
	}

}

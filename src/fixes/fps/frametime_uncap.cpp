#include "frametime_uncap.h"

#include "console.h"

#include <cstring>
#include <iterator>

namespace p2sr {

	namespace {
		// the frame time floor in seconds: 1000 fps.
		constexpr double engine_floor{ 0.001 };
	}

	FrametimeUncap::~FrametimeUncap( ) {
		remove( );
	}

	bool FrametimeUncap::install( ) {
		remove( );

		// where does the load read its floor from?
		const found_signature_t clamp = sdk::frametime_clamp.find( );
		const marked_code_t&    load  = clamp.mark( 1 );
		const Address           floor = clamp.mark( 2 ).lead( );

		double value{ };
		if( !sdk::engine( ).contains( floor, sizeof( value ) ) )
			return false;

		// it has to be the engine's 1 ms, not some other clamp.
		std::memcpy( &value, floor.as< const void* >( ), sizeof( value ) );

		if( value != engine_floor )
			return false;

		// the skip goes over the start of the load.
		const auto* bytes = load.m_start.as< const std::uint8_t* >( );
		m_original.assign( bytes, bytes + load.m_size );
		m_skip.assign( std::begin( frametime_floor_skip ), std::end( frametime_floor_skip ) );
		m_site = load.m_start;

		return true;
	}

	void FrametimeUncap::remove( ) {
		m_patch.remove( );
		m_site = { };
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

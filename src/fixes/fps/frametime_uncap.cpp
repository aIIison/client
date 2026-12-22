#include "frametime_uncap.h"

#include "console.h"
#include "fixes_signatures.h"
#include "signature_patch.h"

#include <cstring>

namespace p2sr {

	FrametimeUncap::~FrametimeUncap( ) {
		remove( );
	}

	bool FrametimeUncap::install( const portal2_modules_t& modules ) {
		remove( );
		const game::fixes_signatures_t* game   = game::fixes( );
		const Module&                   engine = modules.m_engine;
		if( !game || !engine || !game->frametime_floor )
			return false;

		// the skip covers the start of the floor's load, whole bytes the
		// signature fixes (docs/re/frametime.md).
		if( !signature_patch( game->frametime_floor, game->frametime_floor_load, game->frametime_floor_skip, m_original,
		                      m_skip ) )
			return false;

		// and the load reads the engine's 1 ms, not some other clamp.
		const Address match = engine.find( game->frametime_floor );
		const Address floor = match ? Address{ match.operand< std::uintptr_t >( game->xref_frametime_floor ) }
		                            : Address{ };
		double        value{ };
		if( !engine.contains( floor, sizeof( value ) ) )
			return false;
		std::memcpy( &value, floor.as< const void* >( ), sizeof( value ) );
		if( value != game::frametime_floor_seconds )
			return false;

		m_site = match.add( static_cast< std::ptrdiff_t >( game->frametime_floor_load ) );
		return true;
	}

	void FrametimeUncap::remove( ) {
		m_patch.remove( );
		m_site = { };
	}

	void FrametimeUncap::frame( bool loading ) {
		const bool uncap = installed( ) && uncaps_frametime( m_enabled.load( std::memory_order_relaxed ), loading );
		if( uncap == m_patch.installed( ) )
			return;

		if( !uncap ) {
			m_patch.remove( );
			return;
		}

		// bytes something else changed since install: the floor stays, and
		// the fix stops trying rather than asking the OS every frame.
		if( !m_patch.install( m_site.as< void* >( ), m_original, m_skip ) ) {
			m_site = { };
			console_print( "[p2sr] frametime_uncap: Host_AccumulateTime's frame time floor was changed by something "
			               "else; the engine's floor stays\n" );
		}
	}

}

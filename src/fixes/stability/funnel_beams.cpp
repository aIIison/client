#include "funnel_beams.h"

#include "server/edict.h"
#include "server/network_property.h"
#include "server/projected_tractor_beam.h"

namespace p2sr {

	FunnelBeams* FunnelBeams::m_instance{ };

	std::uint32_t always_sent( std::uint32_t edict_flags ) noexcept {
		const std::uint32_t others = edict_flags & ~( sdk::FL_EDICT_DONTSEND | sdk::FL_EDICT_PVSCHECK );

		return others | sdk::FL_EDICT_ALWAYS;
	}

	FunnelBeams::FunnelBeams( )
	    : Feature{ "keep_funnel_beams",
	               "always send a funnel's beam to the players, also after a loaded save, so a portal that shows only "
	               "the funnel's far part can't crash the game" } {
		goes_in( stage_t::first_frame );
	}

	FunnelBeams::~FunnelBeams( ) {
		remove( );
	}

	void FunnelBeams::install( ) {
		m_instance = this;

		if( !m_UpdateTransmitState.install< &UpdateTransmitState >(
		        &sdk::CProjectedTractorBeamEntity::vmt->UpdateTransmitState, sdk::server( ) ) )
			fail( "the funnel's beam wasn't found on this build; a portal shot can crash the game after a loaded save" );
	}

	void FunnelBeams::remove( ) {
		if( m_instance != this )
			return;

		m_UpdateTransmitState.remove( );
		m_instance = nullptr;
	}

	int FunnelBeams::UpdateTransmitState( sdk::CBaseEntity* beam ) {
		const int          as_the_game = m_UpdateTransmitState.original( beam );
		const FunnelBeams* self        = m_instance;
		if( !self || !self->on( ) )
			return as_the_game;

		// a beam that is only being made has no edict yet.
		const sdk::CServerNetworkProperty* const property = beam->GetNetworkable( );
		if( !property || !property->m_pPev )
			return as_the_game;

		std::uint32_t& flags = property->m_pPev->m_fStateFlags;
		flags                = always_sent( flags );

		return static_cast< int >( flags );
	}

}

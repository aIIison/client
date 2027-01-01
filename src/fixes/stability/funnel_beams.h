#pragma once

#include "feature.h"
#include "typed_hook.h"

#include <cstdint>

namespace p2sr {
	namespace sdk {
		class CBaseEntity;
	}

	// an edict's flags with the entity always sent, whatever they said of it before.
	std::uint32_t always_sent( std::uint32_t edict_flags ) noexcept;

	// keep_funnel_beams: a portal shot can't crash the game after a loaded save (docs/re/server_fixes.md). the client sets
	// a funnel's trigger up from its beam without asking whether it has one. a fresh map always sends the beam, a loaded
	// save only while its point at the emitter is in view.
	class FunnelBeams : public Feature< FunnelBeams > {
	public:
		FunnelBeams( );
		~FunnelBeams( ) override;

		void install( ) override;
		void remove( ) override;

	private:
		static int UpdateTransmitState( sdk::CBaseEntity* beam );

		static FunnelBeams* m_instance;

		static inline Hook< int( sdk::CBaseEntity* ) > m_UpdateTransmitState;
	};

}

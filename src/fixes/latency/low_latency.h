#pragma once

#include "feature.h"
#include "tier1/convar.h"

#include <string>

namespace p2sr {

	// low_latency: starts each frame just in time when it would have to queue behind the GPU or the display
	// (docs/re/latency.md). the pacing is in FrameLimiter's wait; this is its row, and what tells of it.
	class LowLatency : public Feature< LowLatency > {
	public:
		LowLatency( );

		void install( ) override;
		void set_enabled( bool on ) override;

		// the graphics vendor's own way, which works with the row on or off, or the client's pacing and why not the
		// vendor's.
		std::string detail( ) const override;

	private:
		// p2sr_pacing_test <ms> and p2sr_latency_timings [0|1].
		static void pacing_test_command( const sdk::CCommand& command );
		static void latency_timings_command( const sdk::CCommand& command );
	};

}

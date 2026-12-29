#pragma once

#include "component.h"
#include "demo_watch.h"

// watching demos from the challenge mode browser and a finished run's panel: PBs and the boards' runs. the player comes
// back to the list the demo was picked from.
namespace p2sr::boards {
	class ChamberWatch : public SelfAdding< ChamberWatch, Component > {
	public:
		ChamberWatch( );

		void install( ) override;
		void remove( ) override;
		void first_frame( ) override;

		DemoWatch& watch( ) noexcept {
			return m_watch;
		}

		// the PB's demo on this computer; false when there is none.
		bool play_local_pb( const char* map );

	private:
		void come_back( );

		DemoWatch m_watch;
	};
}

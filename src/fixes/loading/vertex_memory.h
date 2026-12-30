#pragma once

#include "component.h"
#include "events.h"

struct IDirect3DDevice9;

namespace p2sr {

	namespace sdk {
		class IMaterialSystem;
	}

	// at full speed the game has several copies of its 4 MB buffer for changing vertices in use, and the memory for them came
	// while the player ran: a frame of 5 ms (docs/performance.md, "Hitches in a run"). now it comes when the map has loaded.
	class VertexMemory : public SelfAdding< VertexMemory, Component > {
	public:
		VertexMemory( );

		void install( ) override;

		void on_map_loaded( const map_loaded_event_t& event );

	private:
		IDirect3DDevice9*     m_device{ };
		sdk::IMaterialSystem* m_material_system{ };
	};

}

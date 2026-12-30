#pragma once

#include "component.h"
#include "events.h"

#include <atomic>
#include <memory>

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
		void report( Report& report ) const override;

		// goes in with these two; false when one of them is missing.
		bool install( IDirect3DDevice9* device, sdk::IMaterialSystem* material_system ) noexcept;

		void on_map_loaded( const map_loaded_event_t& event );
		void on_level_end( const level_end_event_t& event );

	private:
		// how many buffers a load got. the call that makes them has it too, so one that comes late tells of its own load,
		// which nobody asks about any more.
		using made_t = std::shared_ptr< std::atomic_int >;

		static made_t not_made_yet( );

		IDirect3DDevice9*     m_device{ };
		sdk::IMaterialSystem* m_material_system{ };
		made_t                m_made{ not_made_yet( ) };
	};

}

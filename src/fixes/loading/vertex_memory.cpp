#include "vertex_memory.h"

#include "fixes.h"
#include "materialsystem/material_system.h"
#include "portal2_context.h"
#include "render/d3d9_api.h"
#include "tier1/functor.h"

#include <array>

namespace p2sr {
	namespace {
		// as the game makes its own, so that DXVK takes them from the same memory.
		constexpr UINT  buffer_size{ 4 << 20 };
		constexpr DWORD buffer_usage{ D3DUSAGE_DYNAMIC | D3DUSAGE_WRITEONLY };

		// two of DXVK's blocks of 16 MB, more than the game asked for in a run at 2,000 fps.
		constexpr std::size_t buffer_count{ 8 };

		// makes the buffers, all of them at once, and lets them go: DXVK keeps their memory for a while. nothing is lost
		// when one can't be made.
		class BuffersCall final : public sdk::Functor< BuffersCall > {
		public:
			explicit BuffersCall( IDirect3DDevice9* device ) noexcept : m_device{ device } {
			}

			void Run( ) override {
				std::array< ComPtr< IDirect3DVertexBuffer9 >, buffer_count > buffers;

				for( ComPtr< IDirect3DVertexBuffer9 >& buffer : buffers )
					m_device->CreateVertexBuffer( buffer_size, buffer_usage, 0, D3DPOOL_DEFAULT, buffer.put( ), nullptr );
			}

		private:
			IDirect3DDevice9* m_device;
		};
	}

	VertexMemory::VertexMemory( ) : SelfAdding{ "vertex_memory", stage_t::first_frame } {
		needs< Fixes >( );
	}

	void VertexMemory::install( ) {
		Fixes& fixes = get< Fixes >( );

		m_device          = find_dxvk_device( fixes.modules( ) );
		m_material_system = fixes.interfaces( ).material_system( );

		if( !m_device || !m_material_system ) {
			fail( "the game's graphics device wasn't found; the first run after a load may have one slow frame" );
			return;
		}

		listen< &VertexMemory::on_map_loaded >( );
	}

	// the device belongs to the render thread.
	void VertexMemory::on_map_loaded( const map_loaded_event_t& ) {
		sdk::run_in_render_order( sdk::RenderContextRef{ m_material_system }, *new BuffersCall{ m_device } );
	}

}

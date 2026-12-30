#include "vertex_memory.h"

#include "fixes.h"
#include "materialsystem/material_system.h"
#include "portal2_context.h"
#include "render/d3d9_api.h"
#include "report.h"
#include "tier1/functor.h"

#include <algorithm>
#include <array>
#include <utility>

namespace p2sr {
	namespace {
		// as the game makes its own, so that DXVK takes them from the same memory.
		constexpr UINT  buffer_size{ 4 << 20 };
		constexpr DWORD buffer_usage{ D3DUSAGE_DYNAMIC | D3DUSAGE_WRITEONLY };

		// two of DXVK's blocks of 16 MB, more than the game asked for in a run at 2,000 fps.
		constexpr int buffer_count{ 8 };

		// the render thread hasn't got to them yet.
		constexpr int pending{ -1 };

		// makes the buffers, all of them at once, and lets them go: DXVK keeps their memory for a while. nothing is lost
		// when one can't be made, and the demo says so.
		class BuffersCall final : public sdk::Functor< BuffersCall > {
		public:
			BuffersCall( IDirect3DDevice9* device, std::shared_ptr< std::atomic_int > made ) noexcept
			    : m_device{ device }, m_made{ std::move( made ) } {
			}

			void Run( ) override {
				std::array< ComPtr< IDirect3DVertexBuffer9 >, buffer_count > buffers;
				int                                                          made = 0;

				for( ComPtr< IDirect3DVertexBuffer9 >& buffer : buffers ) {
					const HRESULT result = m_device->CreateVertexBuffer( buffer_size, buffer_usage, 0, D3DPOOL_DEFAULT,
					                                                     buffer.put( ), nullptr );
					if( SUCCEEDED( result ) )
						++made;
				}

				m_made->store( made, std::memory_order_release );
			}

		private:
			IDirect3DDevice9*                  m_device;
			std::shared_ptr< std::atomic_int > m_made;
		};
	}

	VertexMemory::VertexMemory( ) : SelfAdding{ "vertex_memory", stage_t::first_frame } {
		needs< Fixes >( );
	}

	void VertexMemory::install( ) {
		Fixes& fixes = get< Fixes >( );

		if( !install( find_dxvk_device( fixes.modules( ) ), fixes.interfaces( ).material_system( ) ) ) {
			fail( "the game's graphics device wasn't found; the first run after a load may have one slow frame" );
			return;
		}

		listen< &VertexMemory::on_map_loaded >( );
		listen< &VertexMemory::on_level_end >( );
	}

	bool VertexMemory::install( IDirect3DDevice9* device, sdk::IMaterialSystem* material_system ) noexcept {
		if( !device || !material_system )
			return false;

		m_device          = device;
		m_material_system = material_system;

		return true;
	}

	VertexMemory::made_t VertexMemory::not_made_yet( ) {
		return std::make_shared< std::atomic_int >( pending );
	}

	// the device belongs to the render thread.
	void VertexMemory::on_map_loaded( const map_loaded_event_t& ) {
		m_made = not_made_yet( );
		sdk::run_in_render_order( sdk::RenderContextRef{ m_material_system }, *new BuffersCall{ m_device, m_made } );
	}

	// the next level's demo may begin before its map has loaded, and says nothing of this one's buffers.
	void VertexMemory::on_level_end( const level_end_event_t& ) {
		m_made = not_made_yet( );
	}

	void VertexMemory::report( Report& report ) const {
		const int         made   = m_made->load( std::memory_order_acquire );
		const char* const result = made == buffer_count ? "made" : "failed";
		const char* const word   = made == pending ? "pending" : result;

		report.state( "vertex_memory", m_device ? word : "unavailable" );
		report.value( "buffers", std::max( made, 0 ) );
	}

}

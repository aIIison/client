#include "render_d3d9.h"

#include <algorithm>
#include <cmath>

// the renderer's pictures of the game's frame: the still a screen fades in over, the picture held on screen, and the shade.
namespace p2sr {
	// -- the still --

	bool D3d9RenderInterface::capture_still( ) {
		if( !m_in_frame || m_depth != 0 )
			return false;

		m_still_ready = false;

		if( !still_texture( ) )
			return false;

		// the frame last presented, which only the swap chain's front buffer
		// still holds: the back buffer may hold the engine's next drawing
		// already (docs/re/loading_thread.md).
		com_ptr< IDirect3DSwapChain9 > chain;
		com_ptr< IDirect3DSurface9 >   copy;
		com_ptr< IDirect3DSurface9 >   level;

		// read back into system memory for this one copy, then up into the texture.
		if( FAILED( m_device->GetSwapChain( 0, chain.put( ) ) ) ||
		    FAILED( m_device->CreateOffscreenPlainSurface( static_cast< UINT >( m_width ),
		                                                   static_cast< UINT >( m_height ), D3DFMT_A8R8G8B8,
		                                                   D3DPOOL_SYSTEMMEM, copy.put( ), nullptr ) ) ||
		    FAILED( chain->GetFrontBufferData( copy.get( ) ) ) )
			return false;

		if( FAILED( m_still->GetSurfaceLevel( 0, level.put( ) ) ) ||
		    FAILED( m_device->UpdateSurface( copy.get( ), nullptr, level.get( ), nullptr ) ) )
			return false;

		m_still_ready = true;
		return true;
	}

	bool D3d9RenderInterface::still_texture( ) {
		if( m_still && m_still_width == m_width && m_still_height == m_height )
			return true;

		release_still( );

		// made for the back buffer's size.
		if( FAILED( m_device->CreateTexture( static_cast< UINT >( m_width ), static_cast< UINT >( m_height ), 1, 0,
		                                     D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT, m_still.put( ), nullptr ) ) ) {
			release_still( );
			return false;
		}

		m_still_width  = m_width;
		m_still_height = m_height;

		return true;
	}

	void D3d9RenderInterface::draw_still( ) {
		if( !m_in_frame || !m_still_ready )
			return;

		// a still from before a resize is out of date.
		if( m_still_width != m_width || m_still_height != m_height )
			return;

		// opaque, whatever the copy's alpha holds.
		m_device->SetRenderState( D3DRS_ALPHABLENDENABLE, FALSE );
		draw_texture_quad( m_still.get( ), opaque_white );
		m_device->SetRenderState( D3DRS_ALPHABLENDENABLE, TRUE );
	}

	void D3d9RenderInterface::release_still( ) noexcept {
		m_still.reset( );
		m_still_width  = 0;
		m_still_height = 0;
		m_still_ready  = false;
	}

	// -- the held picture --

	void D3d9RenderInterface::copy_picture( ) {
		release_picture( );

		if( !m_in_frame || !m_back_buffer )
			return;

		// without alpha, so it is as opaque as it is drawn.
		com_ptr< IDirect3DSurface9 > surface;

		const bool made = SUCCEEDED( m_device->CreateTexture( static_cast< UINT >( m_width ),
		                                                      static_cast< UINT >( m_height ), 1, D3DUSAGE_RENDERTARGET,
		                                                      D3DFMT_X8R8G8B8, D3DPOOL_DEFAULT, m_picture.put( ),
		                                                      nullptr ) ) &&
		                  SUCCEEDED( m_picture->GetSurfaceLevel( 0, surface.put( ) ) );

		if( !made || FAILED( m_device->StretchRect( m_back_buffer.get( ), nullptr, surface.get( ), nullptr, D3DTEXF_NONE ) ) )
			release_picture( );
	}

	void D3d9RenderInterface::draw_picture( float opacity ) {
		if( !m_in_frame || !m_picture )
			return;

		const auto alpha = static_cast< std::uint8_t >( std::lround( opacity * 255.0f ) );
		draw_texture_quad( m_picture.get( ), to_d3d_colour( alpha, alpha, alpha, alpha ) );
	}

	void D3d9RenderInterface::release_picture( ) noexcept {
		m_picture.reset( );
	}

	// -- the shade --

	void D3d9RenderInterface::draw_shade( float opacity ) {
		if( !m_in_frame )
			return;

		// #0E0F11.
		const auto alpha = static_cast< std::uint32_t >( opacity * 255.0f );
		draw_texture_quad( nullptr, line_colour( alpha << 24 | 0x0E0F11u ) );
	}
}

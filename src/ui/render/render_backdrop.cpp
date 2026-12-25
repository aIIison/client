#include "render_d3d9.h"

#include <algorithm>
#include <cmath>

// the renderer's pictures of the game's frame: the still a screen fades in over, the picture held on screen, the shade,
// and the blurred backdrop.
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

	// -- the backdrop --

	bool D3d9RenderInterface::capture_backdrop( ) {
		if( !m_in_frame || !m_back_buffer || m_depth != 0 )
			return false;

		m_backdrop_ready = false;

		if( !backdrop_textures( ) )
			return false;

		// the game's frame, small.
		com_ptr< IDirect3DSurface9 > first;

		if( FAILED( m_backdrop[ 0 ]->GetSurfaceLevel( 0, first.put( ) ) ) || !shrink_back_buffer( first.get( ) ) )
			return false;

		// which leaves the result in m_backdrop[ 1 ].
		blur_backdrop( );

		// back to the frame: the back buffer, its size and RmlUi's blending.
		set_target( 0 );
		set_viewport( m_width, m_height );
		m_device->SetVertexShaderConstantF( 0, &m_transformed._11, 4 );
		m_device->SetRenderState( D3DRS_ALPHABLENDENABLE, TRUE );
		m_device->SetRenderState( D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA );
		m_device->SetTexture( 0, nullptr );
		m_textured = true;

		m_backdrop_ready = true;
		return true;
	}

	bool D3d9RenderInterface::backdrop_textures( ) {
		const std::int32_t small_width  = std::max( m_width / 4, 1 );
		const std::int32_t small_height = std::max( m_height / 4, 1 );
		if( m_backdrop[ 0 ] && small_width == m_backdrop_width && small_height == m_backdrop_height )
			return true;

		release_backdrop( );

		// two, for the blur to go back and forth between.
		for( com_ptr< IDirect3DTexture9 >& texture : m_backdrop ) {
			if( FAILED( m_device->CreateTexture( static_cast< UINT >( small_width ),
			                                     static_cast< UINT >( small_height ), 1, D3DUSAGE_RENDERTARGET,
			                                     D3DFMT_X8R8G8B8, D3DPOOL_DEFAULT, texture.put( ), nullptr ) ) ) {
				release_backdrop( );
				return false;
			}
		}

		m_backdrop_width  = small_width;
		m_backdrop_height = small_height;

		return true;
	}

	bool D3d9RenderInterface::shrink_back_buffer( IDirect3DSurface9* target ) {
		IDirect3DSurface9* back_buffer = m_back_buffer.get( );
		if( SUCCEEDED( m_device->StretchRect( back_buffer, nullptr, target, nullptr, D3DTEXF_LINEAR ) ) )
			return true;

		// a multisampled back buffer is resolved at full size first.
		D3DSURFACE_DESC description{ };
		if( FAILED( back_buffer->GetDesc( &description ) ) )
			return false;

		if( !m_backdrop_resolve && FAILED( m_device->CreateRenderTarget( description.Width, description.Height,
		                                                                 D3DFMT_X8R8G8B8, D3DMULTISAMPLE_NONE, 0, FALSE,
		                                                                 m_backdrop_resolve.put( ), nullptr ) ) )
			return false;

		// at its own size, then small.
		IDirect3DSurface9* resolved = m_backdrop_resolve.get( );

		return SUCCEEDED( m_device->StretchRect( back_buffer, nullptr, resolved, nullptr, D3DTEXF_NONE ) ) &&
		       SUCCEEDED( m_device->StretchRect( resolved, nullptr, target, nullptr, D3DTEXF_LINEAR ) );
	}

	void D3d9RenderInterface::blur_backdrop( ) {
		// the passes add four quarter-weight samples each.
		m_device->SetRenderState( D3DRS_SCISSORTESTENABLE, FALSE );
		m_device->SetRenderState( D3DRS_SRCBLEND, D3DBLEND_ONE );
		m_device->SetRenderState( D3DRS_DESTBLEND, D3DBLEND_ONE );
		m_device->SetPixelShader( m_textured_shader.get( ) );

		// they draw at the small textures' size.
		set_viewport( m_backdrop_width, m_backdrop_height );
		const D3DMATRIX projection = ui_projection( static_cast< float >( m_backdrop_width ),
		                                            static_cast< float >( m_backdrop_height ) );
		const float     no_offset[ 4 ]{ };
		m_device->SetVertexShaderConstantF( 0, &projection._11, 4 );
		m_device->SetVertexShaderConstantF( 4, no_offset, 1 );

		// widening offsets (Kawase's blur): a soft blur from few passes.
		blur_pass( m_backdrop[ 0 ].get( ), m_backdrop[ 1 ].get( ), 0.5f );
		blur_pass( m_backdrop[ 1 ].get( ), m_backdrop[ 0 ].get( ), 1.5f );
		blur_pass( m_backdrop[ 0 ].get( ), m_backdrop[ 1 ].get( ), 2.5f );
		blur_pass( m_backdrop[ 1 ].get( ), m_backdrop[ 0 ].get( ), 3.5f );
		blur_pass( m_backdrop[ 0 ].get( ), m_backdrop[ 1 ].get( ), 4.5f );
	}

	void D3d9RenderInterface::blur_pass( IDirect3DTexture9* source, IDirect3DTexture9* target, float offset ) {
		com_ptr< IDirect3DSurface9 > surface;

		if( FAILED( target->GetSurfaceLevel( 0, surface.put( ) ) ) )
			return;

		// from source into target.
		m_device->SetRenderTarget( 0, surface.get( ) );
		m_device->SetTexture( 0, source );

		const float    width   = static_cast< float >( m_backdrop_width );
		const float    height  = static_cast< float >( m_backdrop_height );
		const D3DCOLOR quarter = to_d3d_colour( 64, 64, 64, 64 );

		// the four corners the samples are taken towards.
		const float across = offset / width;
		const float down   = offset / height;
		const float corners[ 4 ][ 2 ]{ { -across, -down }, { across, -down }, { -across, down }, { across, down } };

		// the first sample replaces what the target held, the others add.
		bool first = true;

		for( const auto& [ u, v ] : corners ) {
			m_device->SetRenderState( D3DRS_ALPHABLENDENABLE, first ? FALSE : TRUE );
			first = false;

			const ui_vertex_t quad[ 4 ]{
			    { 0.0f, 0.0f, 0.0f, quarter, u, v },
			    { width, 0.0f, 0.0f, quarter, 1.0f + u, v },
			    { 0.0f, height, 0.0f, quarter, u, 1.0f + v },
			    { width, height, 0.0f, quarter, 1.0f + u, 1.0f + v },
			};

			m_device->DrawPrimitiveUP( D3DPT_TRIANGLESTRIP, 2, quad, sizeof( ui_vertex_t ) );
		}
	}

	void D3d9RenderInterface::release_backdrop( ) noexcept {
		m_backdrop[ 0 ].reset( );
		m_backdrop[ 1 ].reset( );
		m_backdrop_resolve.reset( );
		m_backdrop_width  = 0;
		m_backdrop_height = 0;
		m_backdrop_ready  = false;
	}
}

#include "scene_backdrop.h"

#include "d3d9_util.h"

#include <algorithm>

namespace p2sr {

	namespace {
		// one render state and what it is set to.
		struct render_state_value_t {
			D3DRENDERSTATETYPE m_state;
			DWORD              m_value;
		};

		// a flat picture over what is there, mixed by the blend factor. the colours are the ones already on the screen,
		// so nothing converts them, and the target's alpha stays the scene's.
		constexpr render_state_value_t cover_states[]{
		    { D3DRS_ZENABLE, D3DZB_FALSE },
		    { D3DRS_ZWRITEENABLE, FALSE },
		    { D3DRS_STENCILENABLE, FALSE },
		    { D3DRS_ALPHATESTENABLE, FALSE },
		    { D3DRS_SCISSORTESTENABLE, FALSE },
		    { D3DRS_CLIPPLANEENABLE, 0 },
		    { D3DRS_FOGENABLE, FALSE },
		    { D3DRS_FILLMODE, D3DFILL_SOLID },
		    { D3DRS_CULLMODE, D3DCULL_NONE },
		    { D3DRS_SRGBWRITEENABLE, FALSE },
		    { D3DRS_COLORWRITEENABLE, D3DCOLORWRITEENABLE_RED | D3DCOLORWRITEENABLE_GREEN | D3DCOLORWRITEENABLE_BLUE },
		    { D3DRS_ALPHABLENDENABLE, TRUE },
		    { D3DRS_SEPARATEALPHABLENDENABLE, FALSE },
		    { D3DRS_BLENDOP, D3DBLENDOP_ADD },
		    { D3DRS_SRCBLEND, D3DBLEND_BLENDFACTOR },
		    { D3DRS_DESTBLEND, D3DBLEND_INVBLENDFACTOR },
		};

		// the texture as it is, texel for pixel.
		void set_plain_texture( IDirect3DDevice9* device, IDirect3DTexture9* texture ) noexcept {
			device->SetVertexShader( nullptr );
			device->SetPixelShader( nullptr );
			device->SetTexture( 0, texture );
			device->SetTextureStageState( 0, D3DTSS_COLOROP, D3DTOP_SELECTARG1 );
			device->SetTextureStageState( 0, D3DTSS_COLORARG1, D3DTA_TEXTURE );
			device->SetTextureStageState( 0, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1 );
			device->SetTextureStageState( 0, D3DTSS_ALPHAARG1, D3DTA_TEXTURE );
			device->SetTextureStageState( 0, D3DTSS_TEXCOORDINDEX, 0 );
			device->SetTextureStageState( 0, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_DISABLE );
			device->SetTextureStageState( 1, D3DTSS_COLOROP, D3DTOP_DISABLE );
			device->SetTextureStageState( 1, D3DTSS_ALPHAOP, D3DTOP_DISABLE );

			device->SetSamplerState( 0, D3DSAMP_SRGBTEXTURE, 0 );
			device->SetSamplerState( 0, D3DSAMP_MINFILTER, D3DTEXF_POINT );
			device->SetSamplerState( 0, D3DSAMP_MAGFILTER, D3DTEXF_POINT );
			device->SetSamplerState( 0, D3DSAMP_MIPFILTER, D3DTEXF_NONE );
			device->SetSamplerState( 0, D3DSAMP_ADDRESSU, D3DTADDRESS_CLAMP );
			device->SetSamplerState( 0, D3DSAMP_ADDRESSV, D3DTADDRESS_CLAMP );
		}
	}

	void SceneBackdrop::set_device( IDirect3DDevice9* device ) noexcept {
		m_device.store( device, std::memory_order_release );
		if( !device )
			release( );
	}

	void SceneBackdrop::release( ) noexcept {
		m_state.reset( );
		m_copy_surface.reset( );
		m_copy.reset( );
		m_format = D3DFMT_UNKNOWN;
		m_width  = 0;
		m_height = 0;
		m_kept   = false;
		m_refused.store( false, std::memory_order_relaxed );
	}

	bool SceneBackdrop::make_copy( IDirect3DDevice9* device, const D3DSURFACE_DESC& target ) noexcept {
		if( m_copy && m_format == target.Format && m_width >= target.Width && m_height >= target.Height )
			return true;

		// it only grows, so views of several sizes share one.
		const UINT width  = std::max( m_width, target.Width );
		const UINT height = std::max( m_height, target.Height );
		release( );

		if( FAILED( device->CreateTexture( width, height, 1, D3DUSAGE_RENDERTARGET, target.Format, D3DPOOL_DEFAULT,
		                                   m_copy.put( ), nullptr ) ) ||
		    FAILED( m_copy->GetSurfaceLevel( 0, m_copy_surface.put( ) ) ) ||
		    FAILED( device->CreateStateBlock( D3DSBT_ALL, m_state.put( ) ) ) ) {
			release( );
			return false;
		}

		m_format = target.Format;
		m_width  = width;
		m_height = height;

		return true;
	}

	void SceneBackdrop::keep( ) noexcept {
		m_kept = false;

		IDirect3DDevice9* const device = m_device.load( std::memory_order_acquire );
		if( !device )
			return;

		com_ptr< IDirect3DSurface9 > target;
		D3DSURFACE_DESC              description{ };
		if( FAILED( device->GetRenderTarget( 0, target.put( ) ) ) || !target || FAILED( target->GetDesc( &description ) ) )
			return;

		const RECT whole{ 0, 0, static_cast< LONG >( description.Width ), static_cast< LONG >( description.Height ) };
		m_kept = make_copy( device, description ) &&
		         SUCCEEDED( device->StretchRect( target.get( ), &whole, m_copy_surface.get( ), &whole, D3DTEXF_NONE ) );

		// a model drawn solid would stay so. a lost device refuses everything until its reset, and shows nothing.
		if( !m_kept && device->TestCooperativeLevel( ) == D3D_OK )
			m_refused.store( true, std::memory_order_relaxed );
	}

	void SceneBackdrop::cover( float amount ) noexcept {
		IDirect3DDevice9* const device = m_device.load( std::memory_order_acquire );
		const bool              kept   = m_kept;
		m_kept                         = false;

		D3DVIEWPORT9 area{ };
		if( !device || !kept || FAILED( device->GetViewport( &area ) ) || FAILED( m_state->Capture( ) ) )
			return;

		draw( device, area, amount );

		// the game's state comes back after a failed draw too.
		m_state->Apply( );
	}

	void SceneBackdrop::draw( IDirect3DDevice9* device, const D3DVIEWPORT9& area, float amount ) const noexcept {
		for( const render_state_value_t& state : cover_states )
			device->SetRenderState( state.m_state, state.m_value );

		const auto mixed = static_cast< DWORD >( std::clamp( amount, 0.0f, 1.0f ) * 255.0f + 0.5f );
		device->SetRenderState( D3DRS_BLENDFACTOR, D3DCOLOR_ARGB( mixed, mixed, mixed, mixed ) );
		set_plain_texture( device, m_copy.get( ) );

		// the view's part of the copy, which holds the target from its corner on.
		const auto    left   = static_cast< float >( area.X );
		const auto    top    = static_cast< float >( area.Y );
		const float   right  = left + static_cast< float >( area.Width );
		const float   bottom = top + static_cast< float >( area.Height );
		const auto    width  = static_cast< float >( m_width );
		const auto    height = static_cast< float >( m_height );
		screen_quad_t quad   = screen_quad( left, top, right, bottom );

		for( screen_vertex_t& vertex : quad ) {
			vertex.m_u = ( vertex.m_x + 0.5f ) / width;
			vertex.m_v = ( vertex.m_y + 0.5f ) / height;
		}

		draw_screen_quad( device, quad );
	}

}

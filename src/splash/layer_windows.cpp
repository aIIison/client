#include "layer_windows.h"

namespace p2sr::splash {
	bool Layer::make( IDCompositionDevice* composition, IDCompositionVisual* all, IDCompositionVisual* below ) {
		if( FAILED( composition->CreateEffectGroup( &m_look ) ) || FAILED( composition->CreateVisual( &m_visual ) ) )
			return false;

		m_composition = composition;
		m_look->SetOpacity( 0.0f );
		m_visual->SetEffect( m_look.Get( ) );

		return SUCCEEDED( all->AddVisual( m_visual.Get( ), TRUE, below ) );
	}

	bool Layer::place( ID3D11DeviceContext* context, const layer_t& layer ) {
		const image_t& picture = layer.m_image;
		const auto     width   = static_cast< UINT >( picture.m_width );
		const auto     height  = static_cast< UINT >( picture.m_height );

		ComPtr< IDCompositionSurface > surface;
		ComPtr< ID3D11Texture2D >      texture;
		POINT                          place{ };

		if( !m_composition || picture.m_pixels.empty( ) ||
		    FAILED( m_composition->CreateSurface( width, height, DXGI_FORMAT_R8G8B8A8_UNORM, DXGI_ALPHA_MODE_PREMULTIPLIED,
		                                          &surface ) ) ||
		    FAILED( surface->BeginDraw( nullptr, IID_PPV_ARGS( &texture ), &place ) ) )
			return false;

		const auto      left = static_cast< UINT >( place.x );
		const auto      top  = static_cast< UINT >( place.y );
		const D3D11_BOX box{ left, top, 0, left + width, top + height, 1 };
		context->UpdateSubresource( texture.Get( ), 0, &box, picture.m_pixels.data( ), width * 4, 0 );
		surface->EndDraw( );

		m_visual->SetContent( surface.Get( ) );
		m_visual->SetOffsetX( static_cast< float >( layer.m_left ) );
		m_visual->SetOffsetY( static_cast< float >( layer.m_top ) );

		return true;
	}

	bool Layer::show( float shown ) {
		if( !m_look || shown == m_shown )
			return false;

		m_shown = shown;
		m_look->SetOpacity( shown );

		return true;
	}
}

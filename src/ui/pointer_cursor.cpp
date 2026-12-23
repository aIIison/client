#include "pointer_cursor.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace p2sr {
	namespace {
		struct point_t {
			float m_x;
			float m_y;
		};

		// the arrow's outline with its tip at 0, 0, y down, in units of
		// height / 600 pixels: 44 pixels tall on a 1440 pixel high picture.
		constexpr point_t arrow[]{ { 0.0f, 0.0f },  { 0.0f, 16.0f }, { 3.8f, 12.4f }, { 6.4f, 18.4f },
		                           { 8.9f, 17.4f }, { 6.4f, 11.6f }, { 11.3f, 11.6f } };
		constexpr int     arrow_points = sizeof( arrow ) / sizeof( arrow[ 0 ] );

		// the distance from x, y to the outline scaled by scale, negative inside.
		float signed_distance( float x, float y, float scale ) noexcept {
			float nearest = 1e9f;
			bool  inside{ };

			for( int index = 0; index < arrow_points; ++index ) {
				const point_t a{ arrow[ index ].m_x * scale, arrow[ index ].m_y * scale };
				const point_t b{ arrow[ ( index + 1 ) % arrow_points ].m_x * scale,
				                 arrow[ ( index + 1 ) % arrow_points ].m_y * scale };
				const float   ex = b.m_x - a.m_x, ey = b.m_y - a.m_y;
				const float   t = std::clamp( ( ( x - a.m_x ) * ex + ( y - a.m_y ) * ey ) / ( ex * ex + ey * ey ), 0.0f,
				                              1.0f );
				const float   dx = x - ( a.m_x + ex * t ), dy = y - ( a.m_y + ey * t );
				nearest = std::min( nearest, std::sqrt( dx * dx + dy * dy ) );

				if( ( a.m_y > y ) != ( b.m_y > y ) && x < a.m_x + ( y - a.m_y ) * ex / ey )
					inside = !inside;
			}

			return inside ? -nearest : nearest;
		}

		float coverage( float distance ) noexcept {
			return std::clamp( 0.5f - distance, 0.0f, 1.0f );
		}

		struct vertex_t {
			float m_x, m_y, m_z, m_rhw, m_u, m_v;
		};
	}

	PointerCursor::~PointerCursor( ) {
		if( m_texture )
			m_texture->Release( );
	}

	bool PointerCursor::make( IDirect3DDevice9* device, std::int32_t height ) {
		if( m_texture )
			m_texture->Release( );

		m_texture = nullptr;
		m_device  = device;
		m_height  = height;

		const float scale   = static_cast< float >( height ) / 600.0f;
		const float rim     = 0.9f * scale;
		const float shadow  = 2.5f * scale;
		const float shift_x = 0.5f * scale, shift_y = 1.0f * scale;
		m_origin        = std::ceil( rim + 1.0f );
		m_size          = std::ceil( m_origin + 19.0f * scale + shadow + shift_y + 2.0f );
		const auto side = static_cast< UINT >( m_size );

		if( FAILED(
		        device->CreateTexture( side, side, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &m_texture, nullptr ) ) ) {
			m_texture = nullptr;
			return false;
		}

		D3DLOCKED_RECT locked{ };
		if( FAILED( m_texture->LockRect( 0, &locked, nullptr, 0 ) ) )
			return false;

		for( UINT row = 0; row < side; ++row ) {
			auto* pixels = reinterpret_cast< std::uint32_t* >( static_cast< std::uint8_t* >( locked.pBits ) +
			                                                   row * static_cast< UINT >( locked.Pitch ) );

			for( UINT column = 0; column < side; ++column ) {
				const float x = static_cast< float >( column ) + 0.5f - m_origin;
				const float y = static_cast< float >( row ) + 0.5f - m_origin;
				const float d = signed_distance( x, y, scale );

				// a soft shadow below and right, the dark rim, the white face;
				// premultiplied grey over each other.
				const float fall = std::clamp(
				    1.0f - std::max( signed_distance( x - shift_x, y - shift_y, scale ), 0.0f ) / shadow, 0.0f, 1.0f );
				float       alpha  = 0.35f * fall * fall;
				float       grey   = 0.0f;
				const float dark   = coverage( d - rim );
				alpha              = dark + alpha * ( 1.0f - dark );
				grey               = grey * ( 1.0f - dark );
				const float white  = coverage( d );
				grey               = white + grey * ( 1.0f - white );
				alpha              = white + alpha * ( 1.0f - white );
				const auto channel = static_cast< std::uint32_t >(
				    std::lround( alpha > 0.0f ? std::min( grey / alpha, 1.0f ) * 255.0f : 0.0f ) );
				pixels[ column ] = static_cast< std::uint32_t >( std::lround( alpha * 255.0f ) ) << 24 | channel << 16 |
				                   channel << 8 | channel;
			}
		}

		m_texture->UnlockRect( 0 );
		return true;
	}

	void PointerCursor::draw( IDirect3DDevice9* device, float x, float y, bool down, std::int32_t height ) {
		if( ( device != m_device || height != m_height ) && !make( device, height ) )
			return;

		if( !m_texture )
			return;

		// pressed: a little smaller, still at its tip.
		const float    scale = down ? 0.88f : 1.0f;
		const float    left  = x - m_origin * scale - 0.5f;
		const float    top   = y - m_origin * scale - 0.5f;
		const float    size  = m_size * scale;
		const vertex_t quad[]{ { left, top, 0.0f, 1.0f, 0.0f, 0.0f },
		                       { left + size, top, 0.0f, 1.0f, 1.0f, 0.0f },
		                       { left, top + size, 0.0f, 1.0f, 0.0f, 1.0f },
		                       { left + size, top + size, 0.0f, 1.0f, 1.0f, 1.0f } };

		// whatever the UI's drawing set stays as it was.
		IDirect3DStateBlock9* saved{ };
		if( FAILED( device->CreateStateBlock( D3DSBT_ALL, &saved ) ) )
			return;

		device->BeginScene( );
		device->SetVertexShader( nullptr );
		device->SetPixelShader( nullptr );
		device->SetFVF( D3DFVF_XYZRHW | D3DFVF_TEX1 );
		device->SetTexture( 0, m_texture );
		device->SetRenderState( D3DRS_ZENABLE, FALSE );
		device->SetRenderState( D3DRS_CULLMODE, D3DCULL_NONE );
		device->SetRenderState( D3DRS_LIGHTING, FALSE );
		device->SetRenderState( D3DRS_SCISSORTESTENABLE, FALSE );
		device->SetRenderState( D3DRS_ALPHATESTENABLE, FALSE );
		device->SetRenderState( D3DRS_SRGBWRITEENABLE, FALSE );
		device->SetRenderState( D3DRS_ALPHABLENDENABLE, TRUE );
		device->SetRenderState( D3DRS_SRCBLEND, D3DBLEND_SRCALPHA );
		device->SetRenderState( D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA );
		device->SetRenderState( D3DRS_COLORWRITEENABLE, 0xf );
		device->SetTextureStageState( 0, D3DTSS_COLOROP, D3DTOP_SELECTARG1 );
		device->SetTextureStageState( 0, D3DTSS_COLORARG1, D3DTA_TEXTURE );
		device->SetTextureStageState( 0, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1 );
		device->SetTextureStageState( 0, D3DTSS_ALPHAARG1, D3DTA_TEXTURE );
		device->SetTextureStageState( 1, D3DTSS_COLOROP, D3DTOP_DISABLE );
		device->SetTextureStageState( 1, D3DTSS_ALPHAOP, D3DTOP_DISABLE );
		device->SetSamplerState( 0, D3DSAMP_MINFILTER, down ? D3DTEXF_LINEAR : D3DTEXF_POINT );
		device->SetSamplerState( 0, D3DSAMP_MAGFILTER, down ? D3DTEXF_LINEAR : D3DTEXF_POINT );
		device->SetSamplerState( 0, D3DSAMP_ADDRESSU, D3DTADDRESS_CLAMP );
		device->SetSamplerState( 0, D3DSAMP_ADDRESSV, D3DTADDRESS_CLAMP );
		device->SetSamplerState( 0, D3DSAMP_SRGBTEXTURE, FALSE );
		device->DrawPrimitiveUP( D3DPT_TRIANGLESTRIP, 2, quad, sizeof( vertex_t ) );
		device->EndScene( );
		saved->Apply( );
		saved->Release( );
	}
}

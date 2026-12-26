#include "pointer_cursor.h"

#include <algorithm>
#include <cmath>

namespace p2sr {
	namespace {
		struct point_t {
			float m_x;
			float m_y;
		};

		// the arrow's outline with its tip at 0, 0, y down, in units of
		// height / 600 pixels: 44 pixels tall on a 1440 pixel high picture.
		// clang-format off
		constexpr point_t arrow[]{ { 0.0f, 0.0f },  { 0.0f, 16.0f }, { 3.8f, 12.4f }, { 6.4f, 18.4f },
		                           { 8.9f, 17.4f }, { 6.4f, 11.6f }, { 11.3f, 11.6f } };
		constexpr int     arrow_points = sizeof( arrow ) / sizeof( arrow[ 0 ] );
		// clang-format on

		// the distance from x, y to the outline scaled by scale, negative inside.
		float signed_distance( float x, float y, float scale ) noexcept {
			float nearest = 1e9f;
			bool  inside{ };

			for( int index = 0; index < arrow_points; ++index ) {
				// one edge of the outline: from this point to the next.
				const point_t& start  = arrow[ index ];
				const point_t& end    = arrow[ ( index + 1 ) % arrow_points ];
				const float    from_x = start.m_x * scale;
				const float    from_y = start.m_y * scale;
				const float    to_x   = end.m_x * scale;
				const float    to_y   = end.m_y * scale;
				const float    edge_x = to_x - from_x;
				const float    edge_y = to_y - from_y;

				// the point of the edge nearest to x, y, and how far it is.
				const float along = ( ( x - from_x ) * edge_x + ( y - from_y ) * edge_y ) /
				                    ( edge_x * edge_x + edge_y * edge_y );
				const float share      = std::clamp( along, 0.0f, 1.0f );
				const float distance_x = x - ( from_x + edge_x * share );
				const float distance_y = y - ( from_y + edge_y * share );
				nearest                = std::min( nearest, std::sqrt( distance_x * distance_x + distance_y * distance_y ) );

				// a line from x, y to the right crosses the outline an odd number of times when it starts inside.
				const bool level = ( from_y > y ) != ( to_y > y );
				if( level && x < from_x + ( y - from_y ) * edge_x / edge_y )
					inside = !inside;
			}

			return inside ? -nearest : nearest;
		}

		// how much of a pixel is inside a shape whose edge is distance away.
		float coverage( float distance ) noexcept {
			return std::clamp( 0.5f - distance, 0.0f, 1.0f );
		}

		// the arrow's measures in pixels, for its scale.
		struct arrow_size_t {
			float m_scale;
			float m_rim;       // the dark rim's width
			float m_shadow;    // how far the shadow reaches
			float m_offset_x;  // where the shadow falls: right of the arrow and below it
			float m_offset_y;
		};

		// the picture's colour at x, y from the arrow's tip.
		std::uint32_t arrow_pixel( float x, float y, const arrow_size_t& size ) noexcept {
			const float distance = signed_distance( x, y, size.m_scale );

			// a soft shadow, below and to the right.
			const float shadow_distance = signed_distance( x - size.m_offset_x, y - size.m_offset_y, size.m_scale );
			const float fall            = std::clamp( 1.0f - std::max( shadow_distance, 0.0f ) / size.m_shadow, 0.0f, 1.0f );
			float       alpha           = 0.35f * fall * fall;

			// the dark rim over it.
			const float dark = coverage( distance - size.m_rim );
			alpha            = dark + alpha * ( 1.0f - dark );

			// the white face over both. it is the only part that isn't black, so it is the premultiplied grey.
			const float white = coverage( distance );
			alpha             = white + alpha * ( 1.0f - white );

			// the texture isn't premultiplied: divide the grey by the alpha again.
			const float grey    = alpha > 0.0f ? std::min( white / alpha, 1.0f ) * 255.0f : 0.0f;
			const auto  channel = static_cast< std::uint32_t >( std::lround( grey ) );
			const auto  opacity = static_cast< std::uint32_t >( std::lround( alpha * 255.0f ) );

			return opacity << 24 | channel << 16 | channel << 8 | channel;
		}

		struct vertex_t {
			float m_x;
			float m_y;
			float m_z;
			float m_rhw;
			float m_u;
			float m_v;
		};

		// a corner of the arrow's picture, at x, y on the screen.
		vertex_t corner( float x, float y, float u, float v ) noexcept {
			return { x, y, 0.0f, 1.0f, u, v };
		}
	}

	PointerCursor::~PointerCursor( ) {
		release( );
	}

	void PointerCursor::release( ) noexcept {
		if( m_texture )
			m_texture->Release( );

		m_texture = nullptr;
		m_device  = nullptr;
	}

	bool PointerCursor::make( IDirect3DDevice9* device, std::int32_t height ) {
		// the last picture was made for another device or height.
		release( );
		m_device = device;
		m_height = height;

		// how big everything is on this back buffer.
		arrow_size_t size{ };
		size.m_scale    = static_cast< float >( height ) / 600.0f;
		size.m_rim      = 0.9f * size.m_scale;
		size.m_shadow   = 2.5f * size.m_scale;
		size.m_offset_x = 0.5f * size.m_scale;
		size.m_offset_y = 1.0f * size.m_scale;

		m_origin        = std::ceil( size.m_rim + 1.0f );
		m_size          = std::ceil( m_origin + 19.0f * size.m_scale + size.m_shadow + size.m_offset_y + 2.0f );
		const auto side = static_cast< UINT >( m_size );

		if( FAILED(
		        device->CreateTexture( side, side, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &m_texture, nullptr ) ) ) {
			m_texture = nullptr;
			return false;
		}

		D3DLOCKED_RECT locked{ };
		if( FAILED( m_texture->LockRect( 0, &locked, nullptr, 0 ) ) )
			return false;

		// paint it, pixel by pixel.
		for( UINT row = 0; row < side; ++row ) {
			auto*       bytes  = static_cast< std::uint8_t* >( locked.pBits ) + row * static_cast< UINT >( locked.Pitch );
			auto*       pixels = reinterpret_cast< std::uint32_t* >( bytes );
			const float y      = static_cast< float >( row ) + 0.5f - m_origin;

			for( UINT column = 0; column < side; ++column ) {
				const float x    = static_cast< float >( column ) + 0.5f - m_origin;
				pixels[ column ] = arrow_pixel( x, y, size );
			}
		}

		m_texture->UnlockRect( 0 );

		return true;
	}

	// the arrow's picture blended over what is there. smooth: it isn't drawn at its own size.
	void PointerCursor::set_state( IDirect3DDevice9* device, bool smooth ) const {
		device->SetVertexShader( nullptr );
		device->SetPixelShader( nullptr );
		device->SetFVF( D3DFVF_XYZRHW | D3DFVF_TEX1 );
		device->SetTexture( 0, m_texture );

		// no tests, only alpha blending.
		device->SetRenderState( D3DRS_ZENABLE, FALSE );
		device->SetRenderState( D3DRS_CULLMODE, D3DCULL_NONE );
		device->SetRenderState( D3DRS_LIGHTING, FALSE );
		device->SetRenderState( D3DRS_SCISSORTESTENABLE, FALSE );
		device->SetRenderState( D3DRS_ALPHATESTENABLE, FALSE );
		device->SetRenderState( D3DRS_SRGBWRITEENABLE, FALSE );
		device->SetRenderState( D3DRS_ALPHABLENDENABLE, TRUE );
		device->SetRenderState( D3DRS_SRCBLEND, D3DBLEND_SRCALPHA );
		device->SetRenderState( D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA );
		device->SetRenderState( D3DRS_COLORWRITEENABLE, all_colours );

		// the texture's own colour and alpha.
		device->SetTextureStageState( 0, D3DTSS_COLOROP, D3DTOP_SELECTARG1 );
		device->SetTextureStageState( 0, D3DTSS_COLORARG1, D3DTA_TEXTURE );
		device->SetTextureStageState( 0, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1 );
		device->SetTextureStageState( 0, D3DTSS_ALPHAARG1, D3DTA_TEXTURE );
		device->SetTextureStageState( 1, D3DTSS_COLOROP, D3DTOP_DISABLE );
		device->SetTextureStageState( 1, D3DTSS_ALPHAOP, D3DTOP_DISABLE );

		device->SetSamplerState( 0, D3DSAMP_MINFILTER, smooth ? D3DTEXF_LINEAR : D3DTEXF_POINT );
		device->SetSamplerState( 0, D3DSAMP_MAGFILTER, smooth ? D3DTEXF_LINEAR : D3DTEXF_POINT );
		device->SetSamplerState( 0, D3DSAMP_ADDRESSU, D3DTADDRESS_CLAMP );
		device->SetSamplerState( 0, D3DSAMP_ADDRESSV, D3DTADDRESS_CLAMP );
		device->SetSamplerState( 0, D3DSAMP_SRGBTEXTURE, FALSE );
	}

	void PointerCursor::draw( IDirect3DDevice9* device, float x, float y, bool down, std::int32_t height ) {
		// the picture is made for one device and height.
		const bool changed = device != m_device || height != m_height;
		if( changed && !make( device, height ) )
			return;

		if( !m_texture )
			return;

		// pressed: a little smaller, still at its tip.
		const float scale = down ? 0.88f : 1.0f;
		const float size  = m_size * scale;

		// D3D9 has pixel centres at whole numbers: half a pixel up and left puts the picture on the pixels.
		const float    left = x - m_origin * scale - 0.5f;
		const float    top  = y - m_origin * scale - 0.5f;
		const vertex_t quad[]{
		    corner( left, top, 0.0f, 0.0f ),
		    corner( left + size, top, 1.0f, 0.0f ),
		    corner( left, top + size, 0.0f, 1.0f ),
		    corner( left + size, top + size, 1.0f, 1.0f ),
		};

		// whatever the UI's drawing set stays as it was.
		IDirect3DStateBlock9* saved{ };
		if( FAILED( device->CreateStateBlock( D3DSBT_ALL, &saved ) ) )
			return;

		device->BeginScene( );
		set_state( device, down );
		device->DrawPrimitiveUP( D3DPT_TRIANGLESTRIP, 2, quad, sizeof( vertex_t ) );
		device->EndScene( );

		saved->Apply( );
		saved->Release( );
	}
}

#include "render_d3d9.h"

#include "image.h"

#include <RmlUi/Core/Core.h>
#include <RmlUi/Core/FileInterface.h>
#include <RmlUi/Core/Log.h>

#include <cstring>
#include <vector>

namespace p2sr {
	namespace {
		constexpr DWORD vertex_format{ D3DFVF_XYZ | D3DFVF_DIFFUSE | D3DFVF_TEX1 };

		// what CompiledGeometryHandle points to.
		struct geometry_t {
			com_ptr< IDirect3DVertexBuffer9 > m_vertices;
			com_ptr< IDirect3DIndexBuffer9 >  m_indices;
			UINT                              m_vertex_count;
			UINT                              m_triangles;
		};

		D3DMATRIX identity( ) noexcept {
			D3DMATRIX matrix{ };
			matrix._11 = matrix._22 = matrix._33 = matrix._44 = 1.0f;

			return matrix;
		}

		// textures are A8R8G8B8: BGRA bytes in memory.
		IDirect3DTexture9* create_texture( IDirect3DDevice9* device, const std::uint8_t* rgba, std::int32_t width, std::int32_t height ) {
			IDirect3DTexture9* texture{ };
			if( FAILED( device->CreateTexture( static_cast< UINT >( width ), static_cast< UINT >( height ), 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &texture, nullptr ) ) )
				return nullptr;

			D3DLOCKED_RECT locked{ };
			if( FAILED( texture->LockRect( 0, &locked, nullptr, 0 ) ) ) {
				texture->Release( );
				return nullptr;
			}

			for( std::int32_t y = 0; y < height; ++y ) {
				const std::uint8_t* source = rgba + static_cast< std::size_t >( y ) * width * 4;
				auto*               target = static_cast< std::uint8_t* >( locked.pBits ) + static_cast< std::size_t >( y ) * locked.Pitch;
				for( std::int32_t x = 0; x < width; ++x ) {
					target[ x * 4 + 0 ] = source[ x * 4 + 2 ];
					target[ x * 4 + 1 ] = source[ x * 4 + 1 ];
					target[ x * 4 + 2 ] = source[ x * 4 + 0 ];
					target[ x * 4 + 3 ] = source[ x * 4 + 3 ];
				}
			}
			texture->UnlockRect( 0 );

			return texture;
		}
	}

	D3DMATRIX ui_projection( float width, float height ) noexcept {
		// x' = 2x/w - 1 - 1/w and y' = -2y/h + 1 + 1/h: pixel centres sit on
		// whole coordinates in D3D9, so everything shifts half a pixel.
		D3DMATRIX matrix{ };
		matrix._11 = 2.0f / width;
		matrix._22 = -2.0f / height;
		matrix._33 = 1.0f;
		matrix._41 = -1.0f - 1.0f / width;
		matrix._42 = 1.0f + 1.0f / height;
		matrix._44 = 1.0f;

		return matrix;
	}

	D3d9RenderInterface::~D3d9RenderInterface( ) {
		device_lost( );
	}

	void D3d9RenderInterface::set_device( IDirect3DDevice9* device ) noexcept {
		if( device == m_device )
			return;

		device_lost( );
		m_device = device;
	}

	void D3d9RenderInterface::device_lost( ) noexcept {
		m_state_block.reset( );
		m_saved_target.reset( );
		m_saved_depth.reset( );
		m_in_frame = false;
	}

	bool D3d9RenderInterface::begin_frame( std::int32_t width, std::int32_t height ) {
		if( !m_device || width <= 0 || height <= 0 || m_in_frame )
			return false;
		if( !m_state_block && FAILED( m_device->CreateStateBlock( D3DSBT_ALL, m_state_block.put( ) ) ) )
			return false;
		if( FAILED( m_state_block->Capture( ) ) )
			return false;

		// a state block doesn't hold render targets, so those are saved apart.
		m_device->GetRenderTarget( 0, m_saved_target.put( ) );
		m_device->GetDepthStencilSurface( m_saved_depth.put( ) );

		com_ptr< IDirect3DSurface9 > back_buffer;
		if( SUCCEEDED( m_device->GetBackBuffer( 0, 0, D3DBACKBUFFER_TYPE_MONO, back_buffer.put( ) ) ) )
			m_device->SetRenderTarget( 0, back_buffer.get( ) );
		m_device->SetDepthStencilSurface( nullptr );

		const D3DVIEWPORT9 viewport{ 0, 0, static_cast< DWORD >( width ), static_cast< DWORD >( height ), 0.0f, 1.0f };
		m_device->SetViewport( &viewport );

		IDirect3DDevice9* device = m_device;
		device->SetVertexShader( nullptr );
		device->SetPixelShader( nullptr );
		device->SetFVF( vertex_format );
		device->SetRenderState( D3DRS_ZENABLE, D3DZB_FALSE );
		device->SetRenderState( D3DRS_ZWRITEENABLE, FALSE );
		device->SetRenderState( D3DRS_CULLMODE, D3DCULL_NONE );
		device->SetRenderState( D3DRS_LIGHTING, FALSE );
		device->SetRenderState( D3DRS_FOGENABLE, FALSE );
		device->SetRenderState( D3DRS_STENCILENABLE, FALSE );
		device->SetRenderState( D3DRS_ALPHATESTENABLE, FALSE );
		device->SetRenderState( D3DRS_FILLMODE, D3DFILL_SOLID );
		device->SetRenderState( D3DRS_SHADEMODE, D3DSHADE_GOURAUD );
		device->SetRenderState( D3DRS_CLIPPING, TRUE );
		device->SetRenderState( D3DRS_COLORWRITEENABLE, 0xF );
		device->SetRenderState( D3DRS_SRGBWRITEENABLE, FALSE );
		device->SetRenderState( D3DRS_SCISSORTESTENABLE, FALSE );

		// RmlUi's colours and textures are premultiplied.
		device->SetRenderState( D3DRS_ALPHABLENDENABLE, TRUE );
		device->SetRenderState( D3DRS_SEPARATEALPHABLENDENABLE, FALSE );
		device->SetRenderState( D3DRS_BLENDOP, D3DBLENDOP_ADD );
		device->SetRenderState( D3DRS_SRCBLEND, D3DBLEND_ONE );
		device->SetRenderState( D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA );

		device->SetSamplerState( 0, D3DSAMP_MINFILTER, D3DTEXF_LINEAR );
		device->SetSamplerState( 0, D3DSAMP_MAGFILTER, D3DTEXF_LINEAR );
		device->SetSamplerState( 0, D3DSAMP_MIPFILTER, D3DTEXF_NONE );
		device->SetSamplerState( 0, D3DSAMP_ADDRESSU, D3DTADDRESS_CLAMP );
		device->SetSamplerState( 0, D3DSAMP_ADDRESSV, D3DTADDRESS_CLAMP );
		device->SetSamplerState( 0, D3DSAMP_SRGBTEXTURE, FALSE );
		device->SetTextureStageState( 0, D3DTSS_TEXCOORDINDEX, 0 );
		device->SetTextureStageState( 0, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_DISABLE );
		device->SetTextureStageState( 0, D3DTSS_COLORARG1, D3DTA_TEXTURE );
		device->SetTextureStageState( 0, D3DTSS_COLORARG2, D3DTA_DIFFUSE );
		device->SetTextureStageState( 0, D3DTSS_ALPHAARG1, D3DTA_TEXTURE );
		device->SetTextureStageState( 0, D3DTSS_ALPHAARG2, D3DTA_DIFFUSE );
		device->SetTextureStageState( 1, D3DTSS_COLOROP, D3DTOP_DISABLE );
		device->SetTextureStageState( 1, D3DTSS_ALPHAOP, D3DTOP_DISABLE );
		m_textured = true;
		EnableScissorRegion( false );

		const D3DMATRIX unit       = identity( );
		const D3DMATRIX projection = ui_projection( static_cast< float >( width ), static_cast< float >( height ) );
		device->SetTransform( D3DTS_VIEW, &unit );
		device->SetTransform( D3DTS_PROJECTION, &projection );

		device->BeginScene( );
		m_in_frame = true;

		return true;
	}

	void D3d9RenderInterface::end_frame( ) {
		if( !m_in_frame )
			return;

		m_device->EndScene( );
		m_state_block->Apply( );
		m_device->SetRenderTarget( 0, m_saved_target.get( ) );
		m_device->SetDepthStencilSurface( m_saved_depth.get( ) );
		m_saved_target.reset( );
		m_saved_depth.reset( );
		m_in_frame = false;
	}

	Rml::CompiledGeometryHandle D3d9RenderInterface::CompileGeometry( Rml::Span< const Rml::Vertex > vertices, Rml::Span< const int > indices ) {
		if( !m_device || vertices.empty( ) || indices.empty( ) )
			return 0;

		auto geometry            = new geometry_t{ };
		geometry->m_vertex_count = static_cast< UINT >( vertices.size( ) );
		geometry->m_triangles    = static_cast< UINT >( indices.size( ) / 3 );

		const UINT vertex_bytes = static_cast< UINT >( vertices.size( ) * sizeof( ui_vertex_t ) );
		const UINT index_bytes  = static_cast< UINT >( indices.size( ) * sizeof( std::uint32_t ) );
		void*      data{ };
		if( FAILED( m_device->CreateVertexBuffer( vertex_bytes, D3DUSAGE_WRITEONLY, vertex_format, D3DPOOL_MANAGED, geometry->m_vertices.put( ), nullptr ) ) ||
		    FAILED( m_device->CreateIndexBuffer( index_bytes, D3DUSAGE_WRITEONLY, D3DFMT_INDEX32, D3DPOOL_MANAGED, geometry->m_indices.put( ), nullptr ) ) ) {
			delete geometry;
			return 0;
		}

		if( SUCCEEDED( geometry->m_vertices->Lock( 0, vertex_bytes, &data, 0 ) ) ) {
			auto* target = static_cast< ui_vertex_t* >( data );
			for( std::size_t index = 0; index < vertices.size( ); ++index ) {
				const Rml::Vertex& vertex = vertices[ index ];
				target[ index ]           = { vertex.position.x, vertex.position.y, 0.0f, to_d3d_colour( vertex.colour.red, vertex.colour.green, vertex.colour.blue, vertex.colour.alpha ), vertex.tex_coord.x, vertex.tex_coord.y };
			}
			geometry->m_vertices->Unlock( );
		}

		if( SUCCEEDED( geometry->m_indices->Lock( 0, index_bytes, &data, 0 ) ) ) {
			std::memcpy( data, indices.data( ), index_bytes );
			geometry->m_indices->Unlock( );
		}

		return reinterpret_cast< Rml::CompiledGeometryHandle >( geometry );
	}

	void D3d9RenderInterface::RenderGeometry( Rml::CompiledGeometryHandle handle, Rml::Vector2f translation, Rml::TextureHandle texture ) {
		auto* geometry = reinterpret_cast< geometry_t* >( handle );
		if( !m_in_frame || !geometry )
			return;

		D3DMATRIX world = identity( );
		world._41       = translation.x;
		world._42       = translation.y;
		m_device->SetTransform( D3DTS_WORLD, &world );

		// without a texture the vertex colour is used as is.
		const bool textured = texture != 0;
		m_device->SetTexture( 0, textured ? reinterpret_cast< IDirect3DTexture9* >( texture ) : nullptr );
		if( textured != m_textured ) {
			m_device->SetTextureStageState( 0, D3DTSS_COLOROP, textured ? D3DTOP_MODULATE : D3DTOP_SELECTARG2 );
			m_device->SetTextureStageState( 0, D3DTSS_ALPHAOP, textured ? D3DTOP_MODULATE : D3DTOP_SELECTARG2 );
			m_textured = textured;
		}

		m_device->SetStreamSource( 0, geometry->m_vertices.get( ), 0, sizeof( ui_vertex_t ) );
		m_device->SetIndices( geometry->m_indices.get( ) );
		m_device->DrawIndexedPrimitive( D3DPT_TRIANGLELIST, 0, 0, geometry->m_vertex_count, 0, geometry->m_triangles );
	}

	void D3d9RenderInterface::ReleaseGeometry( Rml::CompiledGeometryHandle handle ) {
		delete reinterpret_cast< geometry_t* >( handle );
	}

	Rml::TextureHandle D3d9RenderInterface::LoadTexture( Rml::Vector2i& texture_dimensions, const Rml::String& source ) {
		Rml::FileInterface* files  = Rml::GetFileInterface( );
		const Rml::FileHandle file = files ? files->Open( source ) : 0;
		if( !file )
			return 0;

		std::vector< std::uint8_t > bytes( files->Length( file ) );
		const std::size_t           read = bytes.empty( ) ? 0 : files->Read( bytes.data( ), bytes.size( ), file );
		files->Close( file );

		image_t image;
		if( read != bytes.size( ) || !decode_tga( bytes.data( ), bytes.size( ), image ) ) {
			Rml::Log::Message( Rml::Log::LT_WARNING, "can't load image %s: only uncompressed or RLE TGA files are supported", source.c_str( ) );
			return 0;
		}

		texture_dimensions = { image.m_width, image.m_height };

		return GenerateTexture( { image.m_pixels.data( ), image.m_pixels.size( ) }, texture_dimensions );
	}

	Rml::TextureHandle D3d9RenderInterface::GenerateTexture( Rml::Span< const Rml::byte > source, Rml::Vector2i source_dimensions ) {
		if( !m_device || source_dimensions.x <= 0 || source_dimensions.y <= 0 || source.size( ) < static_cast< std::size_t >( source_dimensions.x ) * source_dimensions.y * 4 )
			return 0;

		return reinterpret_cast< Rml::TextureHandle >( create_texture( m_device, source.data( ), source_dimensions.x, source_dimensions.y ) );
	}

	void D3d9RenderInterface::ReleaseTexture( Rml::TextureHandle texture ) {
		if( texture )
			reinterpret_cast< IDirect3DTexture9* >( texture )->Release( );
	}

	void D3d9RenderInterface::EnableScissorRegion( bool enable ) {
		if( m_device )
			m_device->SetRenderState( D3DRS_SCISSORTESTENABLE, enable ? TRUE : FALSE );
	}

	void D3d9RenderInterface::SetScissorRegion( Rml::Rectanglei region ) {
		if( !m_device )
			return;

		const RECT rect{ region.Left( ), region.Top( ), region.Right( ), region.Bottom( ) };
		m_device->SetScissorRect( &rect );
	}
}

#include "render_d3d9.h"

#include "os.h"
#include "overlay_shapes.h"
#include "ui_image.h"
#include "ui_images.h"
#include "ui_shaders.h"

#include <RmlUi/Core/Core.h>
#include <RmlUi/Core/FileInterface.h>
#include <RmlUi/Core/Log.h>

#include <cmath>
#include <cstring>
#include <new>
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

			// the vertices' extent, before translation: what a draw covers.
			float m_left;
			float m_top;
			float m_right;
			float m_bottom;
		};

		// textures are A8R8G8B8: BGRA bytes in memory.
		IDirect3DTexture9* create_texture( IDirect3DDevice9* device, const std::uint8_t* rgba, std::int32_t width,
		                                   std::int32_t height ) {
			IDirect3DTexture9* texture{ };

			if( FAILED( device->CreateTexture( static_cast< UINT >( width ), static_cast< UINT >( height ), 1, 0,
			                                   D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &texture, nullptr ) ) )
				return nullptr;

			D3DLOCKED_RECT locked{ };
			if( FAILED( texture->LockRect( 0, &locked, nullptr, 0 ) ) ) {
				texture->Release( );
				return nullptr;
			}

			for( std::int32_t y = 0; y < height; ++y ) {
				const std::uint8_t* source = rgba + static_cast< std::size_t >( y ) * width * 4;
				auto*               target = static_cast< std::uint8_t* >( locked.pBits ) +
				               static_cast< std::size_t >( y ) * locked.Pitch;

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

		// what CompiledFilterHandle points to: a fixed opacity, or a fading
		// document's, asked for when it is drawn.
		struct filter_t {
			float       m_opacity;
			const void* m_document;
		};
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
		if( device_alive( ) ) {
			device_lost( );
			return;
		}

		// releasing objects of an unloaded module would crash; the process
		// is ending, so they are simply forgotten.
		m_state_block.abandon( );
		m_back_buffer.abandon( );

		for( layer_t& layer : m_layers ) {
			layer.m_texture.abandon( );
			layer.m_surface.abandon( );
		}

		m_saved_target.abandon( );
		m_saved_depth.abandon( );
		m_vertex_shader.abandon( );
		m_textured_shader.abandon( );
		m_colour_shader.abandon( );
		m_hidden_shader.abandon( );
		m_scene_texture.abandon( );
		m_scene_level.abandon( );
		m_scene_multisampled.abandon( );
		m_backdrop[ 0 ].abandon( );
		m_backdrop[ 1 ].abandon( );
		m_backdrop_resolve.abandon( );
		m_still.abandon( );
	}

	bool D3d9RenderInterface::device_alive( ) const noexcept {
		// the device's vtable lives in the module that made it.
		return !m_shutting_down || !m_device ||
		       os::module_containing( *reinterpret_cast< void* const* >( m_device ) ) != 0;
	}

	void D3d9RenderInterface::set_device( IDirect3DDevice9* device ) noexcept {
		if( device == m_device )
			return;

		device_lost( );
		m_device = device;
	}

	void D3d9RenderInterface::release_layers( ) noexcept {
		for( layer_t& layer : m_layers ) {
			layer.m_surface.reset( );
			layer.m_texture.reset( );
			layer.m_drawn = { };
		}
	}

	RECT D3d9RenderInterface::whole( ) const noexcept {
		return { 0, 0, static_cast< LONG >( m_width ), static_cast< LONG >( m_height ) };
	}

	RECT D3d9RenderInterface::intersect( const RECT& a, const RECT& b ) noexcept {
		RECT area{ a.left > b.left ? a.left : b.left, a.top > b.top ? a.top : b.top,
		           a.right < b.right ? a.right : b.right, a.bottom < b.bottom ? a.bottom : b.bottom };
		if( area.right <= area.left || area.bottom <= area.top )
			area = { };

		return area;
	}

	RECT D3d9RenderInterface::view_rect( const screen_view_t& view ) noexcept {
		const auto pixel = []( float value ) { return static_cast< LONG >( std::lround( value ) ); };
		return { pixel( view.m_x ), pixel( view.m_y ), pixel( view.m_x + view.m_width ),
		         pixel( view.m_y + view.m_height ) };
	}

	void D3d9RenderInterface::mark_drawn( Rml::LayerHandle layer, const RECT& area ) noexcept {
		const RECT clipped = intersect( area, whole( ) );
		if( layer == 0 || clipped.right <= clipped.left )
			return;

		RECT& drawn = m_layers[ layer - 1 ].m_drawn;
		if( drawn.right <= drawn.left ) {
			drawn = clipped;
			return;
		}

		drawn.left   = clipped.left < drawn.left ? clipped.left : drawn.left;
		drawn.top    = clipped.top < drawn.top ? clipped.top : drawn.top;
		drawn.right  = clipped.right > drawn.right ? clipped.right : drawn.right;
		drawn.bottom = clipped.bottom > drawn.bottom ? clipped.bottom : drawn.bottom;
	}

	void D3d9RenderInterface::device_lost( ) noexcept {
		release_layers( );
		m_back_buffer.reset( );
		m_state_block.reset( );
		m_saved_target.reset( );
		m_saved_depth.reset( );
		m_vertex_shader.reset( );
		m_textured_shader.reset( );
		m_colour_shader.reset( );
		m_hidden_shader.reset( );
		release_backdrop( );
		release_still( );
		release_scene( );
		m_in_frame = false;
	}

	void D3d9RenderInterface::release_scene( ) noexcept {
		m_scene_multisampled.reset( );
		m_scene_level.reset( );
		m_scene_texture.reset( );
		m_scene_width  = 0;
		m_scene_height = 0;
		m_scene_shown  = false;
	}

	void D3d9RenderInterface::release_backdrop( ) noexcept {
		m_backdrop[ 0 ].reset( );
		m_backdrop[ 1 ].reset( );
		m_backdrop_resolve.reset( );
		m_backdrop_width  = 0;
		m_backdrop_height = 0;
		m_backdrop_ready  = false;
	}

	void D3d9RenderInterface::release_still( ) noexcept {
		m_still.reset( );
		m_still_width  = 0;
		m_still_height = 0;
		m_still_ready  = false;
	}

	bool D3d9RenderInterface::capture_still( ) {
		if( !m_in_frame || m_depth != 0 )
			return false;

		m_still_ready = false;

		if( !m_still || m_still_width != m_width || m_still_height != m_height ) {
			release_still( );

			if( FAILED( m_device->CreateTexture( static_cast< UINT >( m_width ), static_cast< UINT >( m_height ), 1, 0,
			                                     D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT, m_still.put( ), nullptr ) ) ) {
				release_still( );
				return false;
			}

			m_still_width  = m_width;
			m_still_height = m_height;
		}

		// the frame last presented, which only the swap chain's front buffer
		// still holds: the back buffer may hold the engine's next drawing
		// already (docs/re/loading_thread.md). read back into system memory
		// for this one copy, then up into the texture.
		com_ptr< IDirect3DSwapChain9 > chain;
		com_ptr< IDirect3DSurface9 >   copy;
		com_ptr< IDirect3DSurface9 >   level;

		if( FAILED( m_device->GetSwapChain( 0, chain.put( ) ) ) ||
		    FAILED( m_device->CreateOffscreenPlainSurface( static_cast< UINT >( m_width ),
		                                                   static_cast< UINT >( m_height ), D3DFMT_A8R8G8B8,
		                                                   D3DPOOL_SYSTEMMEM, copy.put( ), nullptr ) ) ||
		    FAILED( chain->GetFrontBufferData( copy.get( ) ) ) ||
		    FAILED( m_still->GetSurfaceLevel( 0, level.put( ) ) ) ||
		    FAILED( m_device->UpdateSurface( copy.get( ), nullptr, level.get( ), nullptr ) ) )
			return false;

		m_still_ready = true;
		return true;
	}

	// opaque, whatever the copy's alpha holds.
	void D3d9RenderInterface::draw_still( ) {
		if( !m_in_frame || !m_still_ready || m_still_width != m_width || m_still_height != m_height )
			return;

		m_device->SetRenderState( D3DRS_ALPHABLENDENABLE, FALSE );
		draw_texture_quad( m_still.get( ), to_d3d_colour( 255, 255, 255, 255 ) );
		m_device->SetRenderState( D3DRS_ALPHABLENDENABLE, TRUE );
	}

	// the two targets the blur passes go between, at a quarter of the frame's size.
	bool D3d9RenderInterface::backdrop_textures( ) {
		const std::int32_t small_width  = m_width / 4 > 0 ? m_width / 4 : 1;
		const std::int32_t small_height = m_height / 4 > 0 ? m_height / 4 : 1;
		if( m_backdrop[ 0 ] && small_width == m_backdrop_width && small_height == m_backdrop_height )
			return true;

		release_backdrop( );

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

	// the game's frame at a quarter of its size; a multisampled back
	// buffer is resolved at full size first.
	bool D3d9RenderInterface::shrink_back_buffer( IDirect3DSurface9* target ) {
		IDirect3DSurface9* back_buffer = m_back_buffer.get( );
		if( SUCCEEDED( m_device->StretchRect( back_buffer, nullptr, target, nullptr, D3DTEXF_LINEAR ) ) )
			return true;

		D3DSURFACE_DESC description{ };
		if( FAILED( back_buffer->GetDesc( &description ) ) )
			return false;

		if( !m_backdrop_resolve && FAILED( m_device->CreateRenderTarget( description.Width, description.Height,
		                                                                 D3DFMT_X8R8G8B8, D3DMULTISAMPLE_NONE, 0, FALSE,
		                                                                 m_backdrop_resolve.put( ), nullptr ) ) )
			return false;

		if( FAILED( m_device->StretchRect( back_buffer, nullptr, m_backdrop_resolve.get( ), nullptr, D3DTEXF_NONE ) ) ||
		    FAILED( m_device->StretchRect( m_backdrop_resolve.get( ), nullptr, target, nullptr, D3DTEXF_LINEAR ) ) )
			return false;

		return true;
	}

	bool D3d9RenderInterface::capture_backdrop( ) {
		if( !m_in_frame || !m_back_buffer || m_depth != 0 )
			return false;

		m_backdrop_ready = false;

		if( !backdrop_textures( ) )
			return false;

		com_ptr< IDirect3DSurface9 > first;

		if( FAILED( m_backdrop[ 0 ]->GetSurfaceLevel( 0, first.put( ) ) ) )
			return false;

		if( !shrink_back_buffer( first.get( ) ) )
			return false;

		// the passes add four quarter-weight samples each.
		m_device->SetRenderState( D3DRS_SCISSORTESTENABLE, FALSE );
		m_device->SetRenderState( D3DRS_SRCBLEND, D3DBLEND_ONE );
		m_device->SetRenderState( D3DRS_DESTBLEND, D3DBLEND_ONE );
		m_device->SetPixelShader( m_textured_shader.get( ) );
		const D3DVIEWPORT9 small_viewport{
		    0, 0, static_cast< DWORD >( m_backdrop_width ), static_cast< DWORD >( m_backdrop_height ), 0.0f, 1.0f };
		m_device->SetViewport( &small_viewport );
		const D3DMATRIX small_projection = ui_projection( static_cast< float >( m_backdrop_width ),
		                                                  static_cast< float >( m_backdrop_height ) );
		m_device->SetVertexShaderConstantF( 0, &small_projection._11, 4 );
		const float no_offset[ 4 ]{ };
		m_device->SetVertexShaderConstantF( 4, no_offset, 1 );

		// widening offsets (Kawase's blur): a soft blur from few passes.
		blur_pass( m_backdrop[ 0 ].get( ), m_backdrop[ 1 ].get( ), 0.5f );
		blur_pass( m_backdrop[ 1 ].get( ), m_backdrop[ 0 ].get( ), 1.5f );
		blur_pass( m_backdrop[ 0 ].get( ), m_backdrop[ 1 ].get( ), 2.5f );
		blur_pass( m_backdrop[ 1 ].get( ), m_backdrop[ 0 ].get( ), 3.5f );
		blur_pass( m_backdrop[ 0 ].get( ), m_backdrop[ 1 ].get( ), 4.5f );

		// back to the frame: the back buffer, its size and RmlUi's blending.
		set_target( 0 );
		const D3DVIEWPORT9 viewport{ 0,    0,   static_cast< DWORD >( m_width ), static_cast< DWORD >( m_height ),
		                             0.0f, 1.0f };
		m_device->SetViewport( &viewport );
		m_device->SetVertexShaderConstantF( 0, &m_transformed._11, 4 );
		m_device->SetRenderState( D3DRS_ALPHABLENDENABLE, TRUE );
		m_device->SetRenderState( D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA );
		m_device->SetTexture( 0, nullptr );
		m_textured = true;

		m_backdrop_ready = true;
		return true;
	}

	void D3d9RenderInterface::blur_pass( IDirect3DTexture9* source, IDirect3DTexture9* target, float offset ) {
		com_ptr< IDirect3DSurface9 > surface;

		if( FAILED( target->GetSurfaceLevel( 0, surface.put( ) ) ) )
			return;

		m_device->SetRenderTarget( 0, surface.get( ) );
		m_device->SetTexture( 0, source );

		const float    width  = static_cast< float >( m_backdrop_width );
		const float    height = static_cast< float >( m_backdrop_height );
		const D3DCOLOR weight = to_d3d_colour( 64, 64, 64, 64 );
		const float    du = offset / width, dv = offset / height;
		const float    corners[ 4 ][ 2 ]{ { -du, -dv }, { du, -dv }, { -du, dv }, { du, dv } };

		// the first sample replaces what the target held, the others add.
		bool first = true;

		for( const auto& corner : corners ) {
			m_device->SetRenderState( D3DRS_ALPHABLENDENABLE, first ? FALSE : TRUE );
			first               = false;
			const float       u = corner[ 0 ], v = corner[ 1 ];
			const ui_vertex_t quad[ 4 ]{
			    { 0.0f, 0.0f, 0.0f, weight, u, v },
			    { width, 0.0f, 0.0f, weight, 1.0f + u, v },
			    { 0.0f, height, 0.0f, weight, u, 1.0f + v },
			    { width, height, 0.0f, weight, 1.0f + u, 1.0f + v },
			};

			m_device->DrawPrimitiveUP( D3DPT_TRIANGLESTRIP, 2, quad, sizeof( ui_vertex_t ) );
		}
	}

	bool D3d9RenderInterface::create_shaders( ) {
		if( m_vertex_shader )
			return true;

		const auto tokens = []( const std::uint32_t* code ) { return reinterpret_cast< const DWORD* >( code ); };
		if( SUCCEEDED( m_device->CreateVertexShader( tokens( ui_vertex_shader ), m_vertex_shader.put( ) ) ) &&
		    SUCCEEDED( m_device->CreatePixelShader( tokens( ui_textured_shader ), m_textured_shader.put( ) ) ) &&
		    SUCCEEDED( m_device->CreatePixelShader( tokens( ui_colour_shader ), m_colour_shader.put( ) ) ) &&
		    SUCCEEDED( m_device->CreatePixelShader( tokens( ui_hidden_shader ), m_hidden_shader.put( ) ) ) )
			return true;

		m_vertex_shader.reset( );
		m_textured_shader.reset( );
		m_colour_shader.reset( );
		m_hidden_shader.reset( );

		return false;
	}

	bool D3d9RenderInterface::begin_frame( std::int32_t width, std::int32_t height ) {
		if( !m_device || width <= 0 || height <= 0 || m_in_frame || !create_shaders( ) )
			return false;

		if( !m_state_block && FAILED( m_device->CreateStateBlock( D3DSBT_ALL, m_state_block.put( ) ) ) )
			return false;

		if( FAILED( m_state_block->Capture( ) ) )
			return false;

		// a state block doesn't hold render targets, so those are saved apart.
		m_device->GetRenderTarget( 0, m_saved_target.put( ) );
		m_device->GetDepthStencilSurface( m_saved_depth.put( ) );

		if( SUCCEEDED( m_device->GetBackBuffer( 0, 0, D3DBACKBUFFER_TYPE_MONO, m_back_buffer.put( ) ) ) )
			m_device->SetRenderTarget( 0, m_back_buffer.get( ) );

		if( width != m_width || height != m_height )
			release_layers( );

		m_width   = width;
		m_height  = height;
		m_depth   = 0;
		m_scissor = { 0, 0, width, height };
		m_device->SetDepthStencilSurface( nullptr );

		const D3DVIEWPORT9 viewport{ 0, 0, static_cast< DWORD >( width ), static_cast< DWORD >( height ), 0.0f, 1.0f };
		m_device->SetViewport( &viewport );

		set_ui_state( );

		// the vertex shader takes the projection in c0-c3 (rows) and each
		// draw's translation in c4.
		m_projection      = ui_projection( static_cast< float >( width ), static_cast< float >( height ) );
		m_transformed     = m_projection;
		m_transform_set   = false;
		m_scissor_enabled = false;
		m_device->SetVertexShaderConstantF( 0, &m_projection._11, 4 );

		m_device->BeginScene( );
		m_in_frame = true;

		return true;
	}

	void D3d9RenderInterface::set_ui_state( ) {
		IDirect3DDevice9* device = m_device;
		device->SetVertexShader( m_vertex_shader.get( ) );
		device->SetPixelShader( m_textured_shader.get( ) );
		device->SetFVF( vertex_format );
		device->SetRenderState( D3DRS_ZENABLE, D3DZB_FALSE );
		device->SetRenderState( D3DRS_ZWRITEENABLE, FALSE );
		device->SetRenderState( D3DRS_CULLMODE, D3DCULL_NONE );
		device->SetRenderState( D3DRS_FOGENABLE, FALSE );
		device->SetRenderState( D3DRS_STENCILENABLE, FALSE );
		device->SetRenderState( D3DRS_ALPHATESTENABLE, FALSE );
		device->SetRenderState( D3DRS_FILLMODE, D3DFILL_SOLID );
		device->SetRenderState( D3DRS_SHADEMODE, D3DSHADE_GOURAUD );
		device->SetRenderState( D3DRS_CLIPPING, TRUE );
		device->SetRenderState( D3DRS_CLIPPLANEENABLE, 0 );
		device->SetRenderState( D3DRS_DEPTHBIAS, 0 );
		device->SetRenderState( D3DRS_SLOPESCALEDEPTHBIAS, 0 );
		device->SetRenderState( D3DRS_MULTISAMPLEANTIALIAS, TRUE );
		device->SetRenderState( D3DRS_MULTISAMPLEMASK, 0xFFFFFFFF );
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
		m_textured = true;
	}

	void D3d9RenderInterface::end_frame( ) {
		if( !m_in_frame )
			return;

		m_device->EndScene( );
		m_state_block->Apply( );
		m_device->SetRenderTarget( 0, m_saved_target.get( ) );
		m_device->SetDepthStencilSurface( m_saved_depth.get( ) );
		m_back_buffer.reset( );
		m_saved_target.reset( );
		m_saved_depth.reset( );
		m_in_frame = false;
	}

	Rml::CompiledGeometryHandle D3d9RenderInterface::CompileGeometry( Rml::Span< const Rml::Vertex > vertices,
	                                                                  Rml::Span< const int >         indices ) {
		if( !m_device || vertices.empty( ) || indices.empty( ) )
			return 0;

		auto geometry            = new geometry_t{ };
		geometry->m_vertex_count = static_cast< UINT >( vertices.size( ) );
		geometry->m_triangles    = static_cast< UINT >( indices.size( ) / 3 );
		geometry->m_left = geometry->m_right = vertices[ 0 ].position.x;
		geometry->m_top = geometry->m_bottom = vertices[ 0 ].position.y;

		for( const Rml::Vertex& vertex : vertices ) {
			geometry->m_left   = vertex.position.x < geometry->m_left ? vertex.position.x : geometry->m_left;
			geometry->m_right  = vertex.position.x > geometry->m_right ? vertex.position.x : geometry->m_right;
			geometry->m_top    = vertex.position.y < geometry->m_top ? vertex.position.y : geometry->m_top;
			geometry->m_bottom = vertex.position.y > geometry->m_bottom ? vertex.position.y : geometry->m_bottom;
		}

		const UINT vertex_bytes = static_cast< UINT >( vertices.size( ) * sizeof( ui_vertex_t ) );
		const UINT index_bytes  = static_cast< UINT >( indices.size( ) * sizeof( std::uint32_t ) );
		void*      data{ };

		if( FAILED( m_device->CreateVertexBuffer( vertex_bytes, D3DUSAGE_WRITEONLY, vertex_format, D3DPOOL_MANAGED,
		                                          geometry->m_vertices.put( ), nullptr ) ) ||
		    FAILED( m_device->CreateIndexBuffer( index_bytes, D3DUSAGE_WRITEONLY, D3DFMT_INDEX32, D3DPOOL_MANAGED,
		                                         geometry->m_indices.put( ), nullptr ) ) ) {
			delete geometry;
			return 0;
		}

		if( SUCCEEDED( geometry->m_vertices->Lock( 0, vertex_bytes, &data, 0 ) ) ) {
			auto* target = static_cast< ui_vertex_t* >( data );

			for( std::size_t index = 0; index < vertices.size( ); ++index ) {
				const Rml::Vertex& vertex = vertices[ index ];
				target[ index ]           = {
                    vertex.position.x,
                    vertex.position.y,
                    0.0f,
                    to_d3d_colour( vertex.colour.red, vertex.colour.green, vertex.colour.blue, vertex.colour.alpha ),
                    vertex.tex_coord.x,
                    vertex.tex_coord.y };
			}

			geometry->m_vertices->Unlock( );
		}

		if( SUCCEEDED( geometry->m_indices->Lock( 0, index_bytes, &data, 0 ) ) ) {
			std::memcpy( data, indices.data( ), index_bytes );
			geometry->m_indices->Unlock( );
		}

		return reinterpret_cast< Rml::CompiledGeometryHandle >( geometry );
	}

	std::size_t D3d9RenderInterface::world_vertices( const shape_vertex_t* vertices, std::size_t triangles ) {
		if( !m_vertices ) {
			m_vertices.reset( new( std::nothrow ) ui_vertex_t[ ScreenLines::triangle_capacity * 3 ] );

			if( !m_vertices )
				return 0;
		}

		triangles = triangles < ScreenLines::triangle_capacity ? triangles : ScreenLines::triangle_capacity;
		for( std::size_t index = 0; index < triangles * 3; ++index ) {
			const shape_vertex_t& vertex = vertices[ index ];
			m_vertices[ index ]          = { vertex.m_x, vertex.m_y, vertex.m_z, line_colour( vertex.m_colour ),
			                                 vertex.m_u, vertex.m_v };
		}

		return triangles;
	}

	void D3d9RenderInterface::draw_shapes( const shape_vertex_t* vertices, std::size_t triangles,
	                                       Rml::TextureHandle texture, const screen_view_t* clip ) {
		if( !m_in_frame || !vertices || triangles == 0 )
			return;

		const float offset[ 4 ]{ };
		m_device->SetVertexShaderConstantF( 4, offset, 1 );
		m_device->SetTexture( 0, texture_of( texture ) );
		m_device->SetPixelShader( texture ? m_textured_shader.get( ) : m_colour_shader.get( ) );
		m_textured = texture != 0;

		if( !clip ) {
			draw_triangles( vertices, triangles );
			return;
		}

		const RECT area = intersect( view_rect( *clip ), m_scissor_enabled ? m_scissor : whole( ) );
		if( area.right <= area.left || area.bottom <= area.top )
			return;

		m_device->SetScissorRect( &area );
		m_device->SetRenderState( D3DRS_SCISSORTESTENABLE, TRUE );
		draw_triangles( vertices, triangles );
		m_device->SetRenderState( D3DRS_SCISSORTESTENABLE, m_scissor_enabled ? TRUE : FALSE );
		m_device->SetScissorRect( &m_scissor );
	}

	void D3d9RenderInterface::draw_triangles( const shape_vertex_t* vertices, std::size_t triangles ) {
		for( std::size_t done = 0; done < triangles; ) {
			const std::size_t count = world_vertices( vertices + done * 3, triangles - done );
			if( count == 0 )
				return;

			m_device->DrawPrimitiveUP( D3DPT_TRIANGLELIST, static_cast< UINT >( count ), m_vertices.get( ),
			                           sizeof( ui_vertex_t ) );
			done += count;
		}
	}

	bool D3d9RenderInterface::scene_target( UINT width, UINT height, D3DMULTISAMPLE_TYPE samples, DWORD quality ) {
		if( m_scene_texture && width == m_scene_width && height == m_scene_height && samples == m_scene_samples &&
		    quality == m_scene_quality )
			return true;

		// a render target drawn with a depth stencil must have its samples.
		release_scene( );

		if( FAILED( m_device->CreateTexture( width, height, 1, D3DUSAGE_RENDERTARGET, D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT,
		                                     m_scene_texture.put( ), nullptr ) ) ||
		    FAILED( m_scene_texture->GetSurfaceLevel( 0, m_scene_level.put( ) ) ) ||
		    ( samples != D3DMULTISAMPLE_NONE &&
		      FAILED( m_device->CreateRenderTarget( width, height, D3DFMT_A8R8G8B8, samples, quality, FALSE,
		                                            m_scene_multisampled.put( ), nullptr ) ) ) ) {
			release_scene( );
			return false;
		}

		m_scene_width   = width;
		m_scene_height  = height;
		m_scene_samples = samples;
		m_scene_quality = quality;

		return true;
	}

	// inset: a split-screen view's own rect, which it then draws in; null for the whole screen.
	void D3d9RenderInterface::clear_scene( const RECT* inset ) {
		// the frame's first view to draw clears the whole picture; a later
		// split-screen view only its own rect, beside the earlier one's (or
		// over it, a picture-in-picture inset).
		if( !inset || !m_scene_cleared ) {
			m_device->Clear( 0, nullptr, D3DCLEAR_TARGET, 0, 0.0f, 0 );
			m_scene_cleared = true;
		}
		else {
			const D3DRECT rect{ inset->left, inset->top, inset->right, inset->bottom };
			m_device->Clear( 1, &rect, D3DCLEAR_TARGET, 0, 0.0f, 0 );
		}

		if( inset ) {
			m_device->SetScissorRect( inset );
			m_device->SetRenderState( D3DRS_SCISSORTESTENABLE, TRUE );
		}
	}

	void D3d9RenderInterface::draw_scene_triangles( const screen_frame_t& frame, bool tested ) {
		const D3DMATRIX projection = ui_projection( static_cast< float >( m_scene_width ),
		                                            static_cast< float >( m_scene_height ) );
		const float     offset[ 4 ]{ };
		m_device->SetVertexShaderConstantF( 0, &projection._11, 4 );
		m_device->SetVertexShaderConstantF( 4, offset, 1 );

		// the dash in dp, as the world drawing's weights (world_draw.cpp).
		const float dp = static_cast< float >( m_scene_height ) / 900.0f;
		const float look[ 4 ]{ overlay::dash_period * dp, overlay::dash_length * dp, overlay::hidden_fill,
		                       overlay::hidden_edge };
		m_device->SetPixelShaderConstantF( 0, look, 1 );

		// what the scene hides first, then what it doesn't: each pixel is
		// one or the other. without the depth, all of it as in view.
		if( tested ) {
			m_device->SetRenderState( D3DRS_ZENABLE, D3DZB_TRUE );
			m_device->SetRenderState( D3DRS_ZFUNC, D3DCMP_GREATER );
			m_device->SetPixelShader( m_hidden_shader.get( ) );
			draw_triangles( frame.m_vertices.data( ), frame.m_triangles );
			m_device->SetRenderState( D3DRS_ZFUNC, D3DCMP_LESSEQUAL );
		}

		m_device->SetPixelShader( m_colour_shader.get( ) );
		draw_triangles( frame.m_vertices.data( ), frame.m_triangles );
	}

	bool D3d9RenderInterface::draw_scene_shapes( const screen_frame_t& frame ) {
		if( !m_device || m_in_frame || !create_shaders( ) )
			return false;

		// a split-screen view after the frame's first joins its picture.
		const bool split = frame.m_view != 0;
		const bool later = frame.m_view > 1;
		if( !later )
			m_scene_cleared = false;

		if( frame.m_triangles == 0 ) {
			m_scene_shown = later && m_scene_shown;
			return true;
		}

		// the depth bound now is the scene's only when it covers the screen
		// and the view does: one full-screen 3D view, or in split screen
		// the view's own rect.
		com_ptr< IDirect3DSurface9 > depth;
		com_ptr< IDirect3DSurface9 > back_buffer;
		D3DSURFACE_DESC              depth_description{ };
		D3DSURFACE_DESC              back_description{ };
		D3DVIEWPORT9                 viewport{ };

		if( FAILED( m_device->GetBackBuffer( 0, 0, D3DBACKBUFFER_TYPE_MONO, back_buffer.put( ) ) ) ||
		    FAILED( back_buffer->GetDesc( &back_description ) ) || FAILED( m_device->GetViewport( &viewport ) ) )
			return false;

		const bool has_depth = SUCCEEDED( m_device->GetDepthStencilSurface( depth.put( ) ) ) && depth &&
		                       SUCCEEDED( depth->GetDesc( &depth_description ) );
		if( !has_depth && !split )
			return false;

		const UINT width  = back_description.Width;
		const UINT height = back_description.Height;
		const RECT area   = split ? view_rect( frame.m_area )
		                          : RECT{ 0, 0, static_cast< LONG >( width ), static_cast< LONG >( height ) };

		const bool tested = has_depth && depth_description.Width == width && depth_description.Height == height &&
		                    static_cast< LONG >( viewport.X ) == area.left &&
		                    static_cast< LONG >( viewport.Y ) == area.top &&
		                    static_cast< LONG >( viewport.Width ) == area.right - area.left &&
		                    static_cast< LONG >( viewport.Height ) == area.bottom - area.top;
		if( !tested && !split )
			return false;

		// a target drawn with the depth takes its samples; without it, the
		// picture keeps the ones it has.
		const bool                kept_target = m_scene_texture && m_scene_width == width && m_scene_height == height;
		const D3DMULTISAMPLE_TYPE samples     = tested ? depth_description.MultiSampleType
		                                               : ( kept_target ? m_scene_samples : D3DMULTISAMPLE_NONE );

		const DWORD quality = tested ? depth_description.MultiSampleQuality : ( kept_target ? m_scene_quality : 0 );
		if( !scene_target( width, height, samples, quality ) )
			return false;

		if( !m_state_block && FAILED( m_device->CreateStateBlock( D3DSBT_ALL, m_state_block.put( ) ) ) )
			return false;

		if( FAILED( m_state_block->Capture( ) ) )
			return false;

		com_ptr< IDirect3DSurface9 > saved_target;
		m_device->GetRenderTarget( 0, saved_target.put( ) );

		IDirect3DSurface9* target = m_scene_multisampled ? m_scene_multisampled.get( ) : m_scene_level.get( );
		m_device->SetRenderTarget( 0, target );

		if( !tested && has_depth )
			m_device->SetDepthStencilSurface( nullptr );

		set_ui_state( );
		m_device->SetTexture( 0, nullptr );
		clear_scene( split ? &area : nullptr );
		draw_scene_triangles( frame, tested );

		if( m_scene_multisampled )
			m_device->StretchRect( m_scene_multisampled.get( ), nullptr, m_scene_level.get( ), nullptr, D3DTEXF_NONE );

		// the target first: setting it resets the viewport and scissor rect,
		// which the state block puts back.
		m_device->SetRenderTarget( 0, saved_target.get( ) );

		if( !tested && has_depth )
			m_device->SetDepthStencilSurface( depth.get( ) );

		m_state_block->Apply( );
		m_scene_shown = true;

		return true;
	}

	void D3d9RenderInterface::composite_scene( ) {
		if( !m_in_frame || !m_scene_shown || !m_scene_texture || m_scene_width != static_cast< UINT >( m_width ) ||
		    m_scene_height != static_cast< UINT >( m_height ) )
			return;

		draw_texture_quad( m_scene_texture.get( ), to_d3d_colour( 255, 255, 255, 255 ) );
	}

	void D3d9RenderInterface::draw_texture_quad( IDirect3DTexture9* texture, D3DCOLOR colour ) {
		const float       right  = static_cast< float >( m_width );
		const float       bottom = static_cast< float >( m_height );
		const ui_vertex_t quad[ 4 ]{ { 0.0f, 0.0f, 0.0f, colour, 0.0f, 0.0f },
		                             { right, 0.0f, 0.0f, colour, 1.0f, 0.0f },
		                             { 0.0f, bottom, 0.0f, colour, 0.0f, 1.0f },
		                             { right, bottom, 0.0f, colour, 1.0f, 1.0f } };
		const float       offset[ 4 ]{ };

		m_device->SetVertexShaderConstantF( 0, &m_projection._11, 4 );
		m_device->SetVertexShaderConstantF( 4, offset, 1 );
		m_device->SetTexture( 0, texture );
		m_device->SetPixelShader( m_textured_shader.get( ) );
		m_textured = true;
		m_device->DrawPrimitiveUP( D3DPT_TRIANGLESTRIP, 2, quad, sizeof( ui_vertex_t ) );
		m_device->SetTexture( 0, nullptr );
		m_device->SetVertexShaderConstantF( 0, &m_transformed._11, 4 );
	}

	void D3d9RenderInterface::RenderGeometry( Rml::CompiledGeometryHandle handle, Rml::Vector2f translation,
	                                          Rml::TextureHandle texture ) {
		auto* geometry = reinterpret_cast< geometry_t* >( handle );
		if( !m_in_frame || !geometry )
			return;

		const float offset[ 4 ]{ translation.x, translation.y, 0.0f, 0.0f };
		m_device->SetVertexShaderConstantF( 4, offset, 1 );

		// the backdrop draws nothing until a capture succeeded.
		IDirect3DTexture9* bound = texture_of( texture );

		if( texture == backdrop_handle( ) ) {
			if( !m_backdrop_ready )
				return;

			bound = m_backdrop[ 1 ].get( );
		}

		// without a texture the vertex colour is used as is.
		const bool textured = texture != 0;
		m_device->SetTexture( 0, textured ? bound : nullptr );

		if( textured != m_textured ) {
			m_device->SetPixelShader( textured ? m_textured_shader.get( ) : m_colour_shader.get( ) );
			m_textured = textured;
		}

		m_device->SetStreamSource( 0, geometry->m_vertices.get( ), 0, sizeof( ui_vertex_t ) );
		m_device->SetIndices( geometry->m_indices.get( ) );

		// a picture drawn nearest pixel, then filtered again for the rest.
		const bool nearest = textured && texture != backdrop_handle( ) && ( texture & nearest_bit ) != 0;
		if( nearest ) {
			m_device->SetSamplerState( 0, D3DSAMP_MINFILTER, D3DTEXF_POINT );
			m_device->SetSamplerState( 0, D3DSAMP_MAGFILTER, D3DTEXF_POINT );
		}

		m_device->DrawIndexedPrimitive( D3DPT_TRIANGLELIST, 0, 0, geometry->m_vertex_count, 0, geometry->m_triangles );

		if( nearest ) {
			m_device->SetSamplerState( 0, D3DSAMP_MINFILTER, D3DTEXF_LINEAR );
			m_device->SetSamplerState( 0, D3DSAMP_MAGFILTER, D3DTEXF_LINEAR );
		}

		// a layer remembers where it was drawn on; under a transform the
		// extent isn't known here, so it counts as everywhere.
		if( top_layer( ) != 0 ) {
			const RECT area = m_transform_set
			                      ? whole( )
			                      : RECT{ static_cast< LONG >( std::floor( geometry->m_left + translation.x ) ),
			                              static_cast< LONG >( std::floor( geometry->m_top + translation.y ) ),
			                              static_cast< LONG >( std::ceil( geometry->m_right + translation.x ) ),
			                              static_cast< LONG >( std::ceil( geometry->m_bottom + translation.y ) ) };
			mark_drawn( top_layer( ), m_scissor_enabled ? intersect( area, m_scissor ) : area );
		}
	}

	void D3d9RenderInterface::ReleaseGeometry( Rml::CompiledGeometryHandle handle ) {
		auto* geometry = reinterpret_cast< geometry_t* >( handle );

		// its buffers belong to DXVK; at process exit DXVK may be gone already.
		if( geometry && !device_alive( ) ) {
			geometry->m_vertices.abandon( );
			geometry->m_indices.abandon( );
		}

		delete geometry;
	}

	Rml::TextureHandle D3d9RenderInterface::LoadTexture( Rml::Vector2i&     texture_dimensions,
	                                                     const Rml::String& source ) {
		// the backdrop's handle stands for whatever texture holds it now.
		// RmlUi passes the path without its leading slash.
		const char*       name   = backdrop_source + 1;
		const std::size_t length = std::strlen( name );
		if( source.size( ) >= length && source.compare( source.size( ) - length, length, name ) == 0 ) {
			texture_dimensions = { 16, 9 };
			return backdrop_handle( );
		}

		// a picture made at run time (ui_images.h).
		image_t image;
		bool    nearest{ };
		if( find_ui_image( source.c_str( ), image, &nearest ) ) {
			texture_dimensions               = { image.m_width, image.m_height };
			const Rml::TextureHandle texture = GenerateTexture( { image.m_pixels.data( ), image.m_pixels.size( ) },
			                                                    texture_dimensions );

			return texture && nearest ? texture | nearest_bit : texture;
		}

		Rml::FileInterface*   files = Rml::GetFileInterface( );
		const Rml::FileHandle file  = files ? files->Open( source ) : 0;
		if( !file )
			return 0;

		std::vector< std::uint8_t > bytes( files->Length( file ) );
		const std::size_t           read = bytes.empty( ) ? 0 : files->Read( bytes.data( ), bytes.size( ), file );
		files->Close( file );

		if( read != bytes.size( ) || !decode_image( bytes.data( ), bytes.size( ), image ) ) {
			Rml::Log::Message(
			    Rml::Log::LT_WARNING,
			    "can't load image %s: only PNG, TGA (uncompressed or RLE) and baseline JPEG files are supported",
			    source.c_str( ) );

			return 0;
		}

		texture_dimensions = { image.m_width, image.m_height };

		return GenerateTexture( { image.m_pixels.data( ), image.m_pixels.size( ) }, texture_dimensions );
	}

	Rml::TextureHandle D3d9RenderInterface::GenerateTexture( Rml::Span< const Rml::byte > source,
	                                                         Rml::Vector2i                source_dimensions ) {
		if( !m_device || source_dimensions.x <= 0 || source_dimensions.y <= 0 ||
		    source.size( ) < static_cast< std::size_t >( source_dimensions.x ) * source_dimensions.y * 4 )
			return 0;

		return reinterpret_cast< Rml::TextureHandle >(
		    create_texture( m_device, source.data( ), source_dimensions.x, source_dimensions.y ) );
	}

	void D3d9RenderInterface::ReleaseTexture( Rml::TextureHandle texture ) {
		// RmlUi may release its textures at process exit, after DXVK is gone.
		// the backdrop's handle isn't a texture RmlUi owns.
		if( texture && texture != backdrop_handle( ) && device_alive( ) )
			texture_of( texture )->Release( );
	}

	D3DMATRIX ui_transformed_projection( const float* transform, const D3DMATRIX& projection ) noexcept {
		// RmlUi's matrices are column-major and multiply column vectors; the
		// shader multiplies a row vector, so transform's storage already is
		// its transpose: the combined matrix is that times the projection.
		D3DMATRIX combined{ };

		for( int row = 0; row < 4; ++row ) {
			for( int column = 0; column < 4; ++column ) {
				float sum{ };

				for( int index = 0; index < 4; ++index )
					sum += transform[ row * 4 + index ] * projection.m[ index ][ column ];

				combined.m[ row ][ column ] = sum;
			}
		}

		return combined;
	}

	void D3d9RenderInterface::SetTransform( const Rml::Matrix4f* transform ) {
		if( !m_in_frame )
			return;

		// null goes back to plain screen space.
		m_transformed   = transform ? ui_transformed_projection( transform->data( ), m_projection ) : m_projection;
		m_transform_set = transform != nullptr;
		m_device->SetVertexShaderConstantF( 0, &m_transformed._11, 4 );
	}

	void D3d9RenderInterface::EnableScissorRegion( bool enable ) {
		m_scissor_enabled = enable;

		if( m_device )
			m_device->SetRenderState( D3DRS_SCISSORTESTENABLE, enable ? TRUE : FALSE );
	}

	void D3d9RenderInterface::SetScissorRegion( Rml::Rectanglei region ) {
		if( !m_device )
			return;

		m_scissor = { region.Left( ), region.Top( ), region.Right( ), region.Bottom( ) };
		m_device->SetScissorRect( &m_scissor );
	}

	Rml::LayerHandle D3d9RenderInterface::top_layer( ) const noexcept {
		if( m_depth == 0 )
			return 0;

		return m_stack[ ( m_depth < max_layers ? m_depth : max_layers ) - 1 ];
	}

	void D3d9RenderInterface::set_target( Rml::LayerHandle layer ) {
		m_device->SetRenderTarget( 0, layer == 0 ? m_back_buffer.get( ) : m_layers[ layer - 1 ].m_surface.get( ) );
		m_device->SetScissorRect( &m_scissor );
	}

	Rml::LayerHandle D3d9RenderInterface::PushLayer( ) {
		Rml::LayerHandle layer = top_layer( );

		if( m_in_frame && m_depth < max_layers ) {
			layer_t& slot = m_layers[ m_depth ];
			if( !slot.m_texture &&
			    SUCCEEDED( m_device->CreateTexture( static_cast< UINT >( m_width ), static_cast< UINT >( m_height ), 1,
			                                        D3DUSAGE_RENDERTARGET, D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT,
			                                        slot.m_texture.put( ), nullptr ) ) ) {
				slot.m_texture->GetSurfaceLevel( 0, slot.m_surface.put( ) );
				slot.m_drawn = whole( );  // what a new texture holds is undefined
			}

			if( slot.m_surface ) {
				layer = static_cast< Rml::LayerHandle >( m_depth + 1 );
				set_target( layer );

				// a layer starts transparent. Only what its last use drew on is
				// cleared: a faded HUD element covers a corner of the
				// screen, not all of it. Clear ignores the scissor rect on some
				// drivers, so the area is given as the clear's rect.
				if( slot.m_drawn.right > slot.m_drawn.left ) {
					DWORD scissor{ };
					m_device->GetRenderState( D3DRS_SCISSORTESTENABLE, &scissor );
					m_device->SetRenderState( D3DRS_SCISSORTESTENABLE, FALSE );
					const D3DRECT area{ slot.m_drawn.left, slot.m_drawn.top, slot.m_drawn.right, slot.m_drawn.bottom };
					m_device->Clear( 1, &area, D3DCLEAR_TARGET, 0, 0.0f, 0 );
					m_device->SetRenderState( D3DRS_SCISSORTESTENABLE, scissor );
					slot.m_drawn = { };
				}
			}
		}

		if( m_depth < max_layers )
			m_stack[ m_depth ] = layer;

		++m_depth;

		return layer;
	}

	void D3d9RenderInterface::CompositeLayers( Rml::LayerHandle source, Rml::LayerHandle destination,
	                                           Rml::BlendMode                               blend_mode,
	                                           Rml::Span< const Rml::CompiledFilterHandle > filters ) {
		// a layer that couldn't be made was drawn into its destination already.
		if( !m_in_frame || source == 0 || source == destination )
			return;

		float opacity = 1.0f;

		for( const Rml::CompiledFilterHandle handle : filters ) {
			const auto* filter = reinterpret_cast< const filter_t* >( handle );
			if( filter )
				opacity *= filter->m_document ? ( m_fade ? m_fade( m_fade_context, filter->m_document ) : 1.0f )
				                              : filter->m_opacity;
		}

		opacity = opacity < 0.0f ? 0.0f : opacity > 1.0f ? 1.0f : opacity;

		set_target( destination );

		// blended, only what was drawn on the layer can change the target;
		// replacing, the rest of the layer is transparent and replaces
		// too.
		const bool replace = blend_mode == Rml::BlendMode::Replace;
		RECT       area    = replace ? whole( ) : m_layers[ source - 1 ].m_drawn;

		if( m_scissor_enabled )
			area = intersect( area, m_scissor );

		if( opacity > 0.0f && area.right > area.left ) {
			// the layer's texels land on the target's pixels one to one.
			const auto alpha = static_cast< std::uint8_t >( std::lround( opacity * 255.0f ) );

			if( replace )
				m_device->SetRenderState( D3DRS_ALPHABLENDENABLE, FALSE );

			m_device->SetScissorRect( &area );
			m_device->SetRenderState( D3DRS_SCISSORTESTENABLE, TRUE );
			draw_texture_quad( m_layers[ source - 1 ].m_texture.get( ), to_d3d_colour( alpha, alpha, alpha, alpha ) );
			m_device->SetRenderState( D3DRS_SCISSORTESTENABLE, m_scissor_enabled ? TRUE : FALSE );
			m_device->SetScissorRect( &m_scissor );

			if( replace )
				m_device->SetRenderState( D3DRS_ALPHABLENDENABLE, TRUE );

			mark_drawn( destination, area );
		}

		// RmlUi keeps drawing to the top layer until it pops it.
		set_target( top_layer( ) );
	}

	void D3d9RenderInterface::PopLayer( ) {
		if( m_depth == 0 )
			return;

		--m_depth;

		if( m_in_frame )
			set_target( top_layer( ) );
	}

	Rml::CompiledFilterHandle D3d9RenderInterface::CompileFilter( const Rml::String&     name,
	                                                              const Rml::Dictionary& parameters ) {
		const auto value = parameters.find( name == fade_filter ? "document" : "value" );
		if( value == parameters.end( ) )
			return 0;

		if( name == fade_filter )
			return reinterpret_cast< Rml::CompiledFilterHandle >( new filter_t{ 1.0f, value->second.Get< void* >( ) } );

		if( name == "opacity" )
			return reinterpret_cast< Rml::CompiledFilterHandle >(
			    new filter_t{ value->second.Get< float >( ), nullptr } );

		return 0;
	}

	void D3d9RenderInterface::ReleaseFilter( Rml::CompiledFilterHandle filter ) {
		delete reinterpret_cast< filter_t* >( filter );
	}
}

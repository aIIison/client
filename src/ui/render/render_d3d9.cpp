#include "render_d3d9.h"

#include "os.h"
#include "ui_image.h"
#include "ui_images.h"
#include "ui_shaders.h"

#include <RmlUi/Core/Core.h>
#include <RmlUi/Core/FileInterface.h>
#include <RmlUi/Core/Log.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <memory>
#include <vector>

// RmlUi's renderer on a D3D9 device: the device, a frame, geometry and textures. Layers, the still and the backdrop,
// and the world overlay are in render_layers.cpp, render_backdrop.cpp and render_world.cpp.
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

			void add( Rml::Vector2f point ) noexcept {
				m_left   = std::min( m_left, point.x );
				m_right  = std::max( m_right, point.x );
				m_top    = std::min( m_top, point.y );
				m_bottom = std::max( m_bottom, point.y );
			}

			// the pixels it covers when it is moved by offset.
			RECT covers( Rml::Vector2f offset ) const noexcept {
				RECT area{ };
				area.left   = static_cast< LONG >( std::floor( m_left + offset.x ) );
				area.top    = static_cast< LONG >( std::floor( m_top + offset.y ) );
				area.right  = static_cast< LONG >( std::ceil( m_right + offset.x ) );
				area.bottom = static_cast< LONG >( std::ceil( m_bottom + offset.y ) );

				return area;
			}
		};

		// a texture of RGBA pixels. textures are A8R8G8B8: BGRA bytes in memory.
		IDirect3DTexture9* create_texture( IDirect3DDevice9* device, const std::uint8_t* rgba, std::int32_t width,
		                                   std::int32_t height ) {
			IDirect3DTexture9* texture{ };

			if( FAILED( device->CreateTexture( static_cast< UINT >( width ), static_cast< UINT >( height ), 1, 0,
			                                   D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &texture, nullptr ) ) )
				return nullptr;

			// a texture that can't be filled is no use.
			D3DLOCKED_RECT locked{ };
			if( FAILED( texture->LockRect( 0, &locked, nullptr, 0 ) ) ) {
				texture->Release( );
				return nullptr;
			}

			// red and blue change places.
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

		// a texture of a picture's DXT1 blocks, a row of blocks at a time.
		IDirect3DTexture9* create_block_texture( IDirect3DDevice9* device, const image_t& picture ) {
			IDirect3DTexture9* texture{ };

			if( FAILED( device->CreateTexture( static_cast< UINT >( picture.m_width ),
			                                   static_cast< UINT >( picture.m_height ), 1, 0, D3DFMT_DXT1,
			                                   D3DPOOL_MANAGED, &texture, nullptr ) ) )
				return nullptr;

			D3DLOCKED_RECT locked{ };
			if( FAILED( texture->LockRect( 0, &locked, nullptr, 0 ) ) ) {
				texture->Release( );
				return nullptr;
			}

			const std::size_t rows      = static_cast< std::size_t >( picture.m_height ) / 4;
			const std::size_t row_bytes = picture.m_pixels.size( ) / rows;

			for( std::size_t row = 0; row < rows; ++row )
				std::memcpy( static_cast< std::uint8_t* >( locked.pBits ) + row * locked.Pitch,
				             picture.m_pixels.data( ) + row * row_bytes, row_bytes );

			texture->UnlockRect( 0 );

			return texture;
		}

		// RmlUi's vertices into a locked buffer, in the device's format.
		void copy_vertices( Rml::Span< const Rml::Vertex > vertices, ui_vertex_t* target ) noexcept {
			for( const Rml::Vertex& vertex : vertices ) {
				const Rml::ColourbPremultiplied colour = vertex.colour;
				target->m_x                            = vertex.position.x;
				target->m_y                            = vertex.position.y;
				target->m_z                            = 0.0f;
				target->m_colour                       = to_d3d_colour( colour.red, colour.green, colour.blue, colour.alpha );
				target->m_u                            = vertex.tex_coord.x;
				target->m_v                            = vertex.tex_coord.y;
				++target;
			}
		}

		// an image file through RmlUi's file interface; false when there is none
		// or it can't be decoded, which the log says.
		bool read_image( const Rml::String& source, image_t& image ) {
			Rml::FileInterface*   files = Rml::GetFileInterface( );
			const Rml::FileHandle file  = files ? files->Open( source ) : 0;
			if( !file )
				return false;

			// the whole file, then its picture.
			std::vector< std::uint8_t > bytes( files->Length( file ) );
			const std::size_t           read = bytes.empty( ) ? 0 : files->Read( bytes.data( ), bytes.size( ), file );
			files->Close( file );

			if( read == bytes.size( ) && decode_image( bytes.data( ), bytes.size( ), image ) )
				return true;

			Rml::Log::Message(
			    Rml::Log::LT_WARNING,
			    "can't load image %s: only PNG, TGA (uncompressed or RLE) and baseline JPEG files are supported",
			    source.c_str( ) );

			return false;
		}
	}

	D3DMATRIX ui_projection( float width, float height ) noexcept {
		// x' = 2x/w - 1 - 1/w and y' = -2y/h + 1 + 1/h: pixel centres sit on
		// whole coordinates in D3D9, so everything shifts half a pixel. depth stays 0: a tilted element's near or far
		// side would be cut off otherwise.
		D3DMATRIX matrix{ };
		matrix._11 = 2.0f / width;
		matrix._22 = -2.0f / height;
		matrix._41 = -1.0f - 1.0f / width;
		matrix._42 = 1.0f + 1.0f / height;
		matrix._44 = 1.0f;

		return matrix;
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

	namespace {
		using point_t = std::array< float, 3 >;

		// a point's x, y and w after the vertex shader.
		point_t projected_point( float x, float y, const D3DMATRIX& projection ) noexcept {
			return { x * projection._11 + y * projection._21 + projection._41,
			         x * projection._12 + y * projection._22 + projection._42,
			         x * projection._14 + y * projection._24 + projection._44 };
		}
	}

	clip_planes_t ui_clip_planes( const RECT& area, const D3DMATRIX& projection ) noexcept {
		// nothing is inside: every side turns everything away.
		if( area.left >= area.right || area.top >= area.bottom ) {
			clip_planes_t none{ };
			none.fill( { 0.0f, 0.0f, 0.0f, -1.0f } );

			return none;
		}

		const float left   = static_cast< float >( area.left );
		const float top    = static_cast< float >( area.top );
		const float right  = static_cast< float >( area.right );
		const float bottom = static_cast< float >( area.bottom );

		const std::array< point_t, 4 > corners{ projected_point( left, top, projection ),
		                                        projected_point( right, top, projection ),
		                                        projected_point( right, bottom, projection ),
		                                        projected_point( left, bottom, projection ) };

		const point_t middle = projected_point( ( left + right ) * 0.5f, ( top + bottom ) * 0.5f, projection );

		// each side's plane goes through its two corners and the eye.
		clip_planes_t planes{ };

		for( std::size_t side = 0; side < corners.size( ); ++side ) {
			const point_t& from = corners[ side ];
			const point_t& to   = corners[ ( side + 1 ) % corners.size( ) ];

			const float x = from[ 1 ] * to[ 2 ] - from[ 2 ] * to[ 1 ];
			const float y = from[ 2 ] * to[ 0 ] - from[ 0 ] * to[ 2 ];
			const float w = from[ 0 ] * to[ 1 ] - from[ 1 ] * to[ 0 ];

			// the area's middle is on the side that stays.
			const float sign = x * middle[ 0 ] + y * middle[ 1 ] + w * middle[ 2 ] < 0.0f ? -1.0f : 1.0f;
			planes[ side ]   = { sign * x, sign * y, 0.0f, sign * w };
		}

		return planes;
	}

	std::optional< soft_box_t > soft_box( Rml::Span< const Rml::Vertex > vertices, Rml::Span< const int > indices ) {
		if( vertices.size( ) != 4 || indices.size( ) != 6 )
			return std::nullopt;

		// the box.
		const Rml::Vertex& first = vertices[ 0 ];
		Rml::Vector2f      low   = first.position;
		Rml::Vector2f      high  = first.position;

		for( const Rml::Vertex& vertex : vertices ) {
			low  = Rml::Math::Min( low, vertex.position );
			high = Rml::Math::Max( high, vertex.position );
		}

		// one colour, no picture, and a corner of the box at every vertex.
		for( const Rml::Vertex& vertex : vertices ) {
			const Rml::Vector2f at     = vertex.position;
			const bool          corner = ( at.x == low.x || at.x == high.x ) && ( at.y == low.y || at.y == high.y );

			if( !corner || vertex.colour != first.colour || vertex.tex_coord != first.tex_coord )
				return std::nullopt;
		}

		// a line thinner than a pixel keeps its middle.
		const Rml::Vector2f inset = Rml::Math::Min( ( high - low ) * 0.5f, Rml::Vector2f( 0.5f ) );
		const Rml::Vector2f outset( 0.5f );

		const auto corners = []( Rml::Vector2f from, Rml::Vector2f to ) {
			return std::array< Rml::Vector2f, 4 >{ from, { to.x, from.y }, to, { from.x, to.y } };
		};

		const std::array< Rml::Vector2f, 4 > inner = corners( low + inset, high - inset );
		const std::array< Rml::Vector2f, 4 > outer = corners( low - outset, high + outset );

		soft_box_t box{ };
		for( std::size_t corner = 0; corner < inner.size( ); ++corner ) {
			box.m_vertices[ corner ]     = { inner[ corner ], first.colour, first.tex_coord };
			box.m_vertices[ corner + 4 ] = { outer[ corner ], Rml::ColourbPremultiplied( 0, 0 ), first.tex_coord };
		}

		// the inside, then a strip along each side.
		box.m_indices   = { 0, 1, 2, 0, 2, 3 };
		std::size_t end = 6;

		for( int side = 0; side < 4; ++side ) {
			const int next = ( side + 1 ) % 4;

			for( const int index : { side, side + 4, next + 4, side, next + 4, next } )
				box.m_indices[ end++ ] = index;
		}

		return box;
	}

	// -- the device --

	D3d9RenderInterface::~D3d9RenderInterface( ) {
		device_lost( );
	}

	void D3d9RenderInterface::set_device( IDirect3DDevice9* device ) noexcept {
		if( device == m_device )
			return;

		device_lost( );
		m_device = device;

		if( !device )
			return;

		// a reference on the module that made the device (DXVK, where its vtable lives), kept until the process ends:
		// the game unloads DXVK when it quits, but on Windows the device stays, and its threads with it.
		const std::uintptr_t module = os::module_containing( *reinterpret_cast< void* const* >( device ) );
		os::load_library( os::module_path( module ).c_str( ) );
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
		release_picture( );
		release_scene( );
		m_in_frame = false;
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

		// all or none.
		m_vertex_shader.reset( );
		m_textured_shader.reset( );
		m_colour_shader.reset( );
		m_hidden_shader.reset( );

		return false;
	}

	// -- a frame --

	bool D3d9RenderInterface::save_state( ) {
		if( !m_state_block && FAILED( m_device->CreateStateBlock( D3DSBT_ALL, m_state_block.put( ) ) ) )
			return false;

		return SUCCEEDED( m_state_block->Capture( ) );
	}

	void D3d9RenderInterface::set_viewport( std::int32_t width, std::int32_t height ) {
		D3DVIEWPORT9 viewport{ };
		viewport.Width  = static_cast< DWORD >( width );
		viewport.Height = static_cast< DWORD >( height );
		viewport.MinZ   = 0.0f;
		viewport.MaxZ   = 1.0f;
		m_device->SetViewport( &viewport );
	}

	bool D3d9RenderInterface::begin_frame( std::int32_t width, std::int32_t height ) {
		if( !m_device || m_in_frame )
			return false;

		if( width <= 0 || height <= 0 )
			return false;

		if( !create_shaders( ) || !save_state( ) )
			return false;

		// a state block doesn't hold render targets, so those are saved apart.
		m_device->GetRenderTarget( 0, m_saved_target.put( ) );
		m_device->GetDepthStencilSurface( m_saved_depth.put( ) );

		// draw to the back buffer, without depth.
		if( SUCCEEDED( m_device->GetBackBuffer( 0, 0, D3DBACKBUFFER_TYPE_MONO, m_back_buffer.put( ) ) ) )
			m_device->SetRenderTarget( 0, m_back_buffer.get( ) );

		// a resize: the layers have the old size.
		if( width != m_width || height != m_height )
			release_layers( );

		m_width   = width;
		m_height  = height;
		m_depth   = 0;
		m_scissor = { 0, 0, width, height };
		m_device->SetDepthStencilSurface( nullptr );

		set_viewport( width, height );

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

		// our shaders and vertices.
		device->SetVertexShader( m_vertex_shader.get( ) );
		device->SetPixelShader( m_textured_shader.get( ) );
		device->SetFVF( vertex_format );

		// every pixel is drawn, whatever the game left on.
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
		device->SetRenderState( D3DRS_COLORWRITEENABLE, all_colours );
		device->SetRenderState( D3DRS_SRGBWRITEENABLE, FALSE );
		device->SetRenderState( D3DRS_SCISSORTESTENABLE, FALSE );

		// RmlUi's colours and textures are premultiplied.
		device->SetRenderState( D3DRS_ALPHABLENDENABLE, TRUE );
		device->SetRenderState( D3DRS_SEPARATEALPHABLENDENABLE, FALSE );
		device->SetRenderState( D3DRS_BLENDOP, D3DBLENDOP_ADD );
		device->SetRenderState( D3DRS_SRCBLEND, D3DBLEND_ONE );
		device->SetRenderState( D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA );

		// textures are filtered and end at their edges.
		set_filter( D3DTEXF_LINEAR );
		device->SetSamplerState( 0, D3DSAMP_MIPFILTER, D3DTEXF_NONE );
		device->SetSamplerState( 0, D3DSAMP_ADDRESSU, D3DTADDRESS_CLAMP );
		device->SetSamplerState( 0, D3DSAMP_ADDRESSV, D3DTADDRESS_CLAMP );
		device->SetSamplerState( 0, D3DSAMP_SRGBTEXTURE, FALSE );
		m_textured = true;
	}

	void D3d9RenderInterface::set_filter( D3DTEXTUREFILTERTYPE filter ) {
		m_device->SetSamplerState( 0, D3DSAMP_MINFILTER, filter );
		m_device->SetSamplerState( 0, D3DSAMP_MAGFILTER, filter );
	}

	void D3d9RenderInterface::end_frame( ) {
		if( !m_in_frame )
			return;

		m_device->EndScene( );

		// the game's state and targets again.
		m_state_block->Apply( );
		m_device->SetRenderTarget( 0, m_saved_target.get( ) );
		m_device->SetDepthStencilSurface( m_saved_depth.get( ) );

		// nothing of the frame is held on to.
		m_back_buffer.reset( );
		m_saved_target.reset( );
		m_saved_depth.reset( );
		m_in_frame = false;
	}

	RECT D3d9RenderInterface::whole( ) const noexcept {
		return { 0, 0, static_cast< LONG >( m_width ), static_cast< LONG >( m_height ) };
	}

	RECT D3d9RenderInterface::intersect( const RECT& a, const RECT& b ) noexcept {
		RECT area{ };
		area.left   = std::max( a.left, b.left );
		area.top    = std::max( a.top, b.top );
		area.right  = std::min( a.right, b.right );
		area.bottom = std::min( a.bottom, b.bottom );

		return empty( area ) ? RECT{ } : area;
	}

	void D3d9RenderInterface::restore_scissor( ) {
		m_device->SetRenderState( D3DRS_SCISSORTESTENABLE, m_scissor_enabled ? TRUE : FALSE );
		m_device->SetScissorRect( &m_scissor );
	}

	void D3d9RenderInterface::draw_texture_quad( IDirect3DTexture9* texture, D3DCOLOR colour ) {
		const float       right  = static_cast< float >( m_width );
		const float       bottom = static_cast< float >( m_height );
		const ui_vertex_t quad[ 4 ]{ { 0.0f, 0.0f, 0.0f, colour, 0.0f, 0.0f },
		                             { right, 0.0f, 0.0f, colour, 1.0f, 0.0f },
		                             { 0.0f, bottom, 0.0f, colour, 0.0f, 1.0f },
		                             { right, bottom, 0.0f, colour, 1.0f, 1.0f } };
		const float       offset[ 4 ]{ };

		// over the whole screen, whatever RmlUi's transform is.
		m_device->SetVertexShaderConstantF( 0, &m_projection._11, 4 );
		m_device->SetVertexShaderConstantF( 4, offset, 1 );
		m_device->SetTexture( 0, texture );
		m_device->SetPixelShader( texture ? m_textured_shader.get( ) : m_colour_shader.get( ) );
		m_textured = texture != nullptr;
		m_device->DrawPrimitiveUP( D3DPT_TRIANGLESTRIP, 2, quad, sizeof( ui_vertex_t ) );

		// RmlUi's transform again.
		m_device->SetTexture( 0, nullptr );
		m_device->SetVertexShaderConstantF( 0, &m_transformed._11, 4 );
	}

	// -- geometry --

	Rml::CompiledGeometryHandle D3d9RenderInterface::CompileGeometry( Rml::Span< const Rml::Vertex > vertices,
	                                                                  Rml::Span< const int >         indices ) {
		if( !m_device || vertices.empty( ) || indices.empty( ) )
			return 0;

		auto geometry = std::make_unique< geometry_t >( );

		// how far it reaches.
		geometry->m_left = geometry->m_right = vertices[ 0 ].position.x;
		geometry->m_top = geometry->m_bottom = vertices[ 0 ].position.y;

		for( const Rml::Vertex& vertex : vertices )
			geometry->add( vertex.position );

		const std::optional< soft_box_t > soft = soft_box( vertices, indices );
		if( soft ) {
			vertices = { soft->m_vertices.data( ), soft->m_vertices.size( ) };
			indices  = { soft->m_indices.data( ), soft->m_indices.size( ) };
		}

		geometry->m_vertex_count = static_cast< UINT >( vertices.size( ) );
		geometry->m_triangles    = static_cast< UINT >( indices.size( ) / 3 );

		// a buffer for the vertices and one for the indices.
		const UINT vertex_bytes = static_cast< UINT >( vertices.size( ) * sizeof( ui_vertex_t ) );
		const UINT index_bytes  = static_cast< UINT >( indices.size( ) * sizeof( std::uint32_t ) );

		if( FAILED( m_device->CreateVertexBuffer( vertex_bytes, D3DUSAGE_WRITEONLY, vertex_format, D3DPOOL_MANAGED,
		                                          geometry->m_vertices.put( ), nullptr ) ) ||
		    FAILED( m_device->CreateIndexBuffer( index_bytes, D3DUSAGE_WRITEONLY, D3DFMT_INDEX32, D3DPOOL_MANAGED,
		                                         geometry->m_indices.put( ), nullptr ) ) )
			return 0;

		// fill both buffers.
		void* data{ };
		if( SUCCEEDED( geometry->m_vertices->Lock( 0, vertex_bytes, &data, 0 ) ) ) {
			copy_vertices( vertices, static_cast< ui_vertex_t* >( data ) );
			geometry->m_vertices->Unlock( );
		}

		if( SUCCEEDED( geometry->m_indices->Lock( 0, index_bytes, &data, 0 ) ) ) {
			std::memcpy( data, indices.data( ), index_bytes );
			geometry->m_indices->Unlock( );
		}

		// RmlUi keeps it until ReleaseGeometry.
		return reinterpret_cast< Rml::CompiledGeometryHandle >( geometry.release( ) );
	}

	void D3d9RenderInterface::RenderGeometry( Rml::CompiledGeometryHandle handle, Rml::Vector2f translation,
	                                          Rml::TextureHandle texture ) {
		const auto* geometry = reinterpret_cast< const geometry_t* >( handle );
		if( !m_in_frame || !geometry )
			return;

		const float offset[ 4 ]{ translation.x, translation.y, 0.0f, 0.0f };
		m_device->SetVertexShaderConstantF( 4, offset, 1 );

		// the backdrop draws nothing until a capture succeeded.
		const bool backdrop = texture == backdrop_handle( );
		if( backdrop && !m_backdrop_ready )
			return;

		IDirect3DTexture9* bound = backdrop ? m_backdrop[ 1 ].get( ) : texture_of( texture );
		m_device->SetTexture( 0, bound );

		// without a texture the vertex colour is used as is.
		const bool textured = texture != 0;
		if( textured != m_textured ) {
			m_device->SetPixelShader( textured ? m_textured_shader.get( ) : m_colour_shader.get( ) );
			m_textured = textured;
		}

		m_device->SetStreamSource( 0, geometry->m_vertices.get( ), 0, sizeof( ui_vertex_t ) );
		m_device->SetIndices( geometry->m_indices.get( ) );

		// a picture drawn nearest pixel, then filtered again for the rest.
		const bool nearest = !backdrop && ( texture & nearest_bit ) != 0;
		if( nearest )
			set_filter( D3DTEXF_POINT );

		m_device->DrawIndexedPrimitive( D3DPT_TRIANGLELIST, 0, 0, geometry->m_vertex_count, 0, geometry->m_triangles );

		if( nearest )
			set_filter( D3DTEXF_LINEAR );

		// a layer remembers where it was drawn on; under a transform the
		// extent isn't known here, so it counts as everywhere.
		if( top_layer( ) != 0 ) {
			const RECT area = m_transform_set ? whole( ) : geometry->covers( translation );
			mark_drawn( top_layer( ), m_scissor_enabled ? intersect( area, m_scissor ) : area );
		}
	}

	void D3d9RenderInterface::ReleaseGeometry( Rml::CompiledGeometryHandle handle ) {
		delete reinterpret_cast< geometry_t* >( handle );
	}

	// -- textures --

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
			texture_dimensions = { image.m_shown_width ? image.m_shown_width : image.m_width, image.m_height };

			if( image.m_dxt1 )
				return m_device ? reinterpret_cast< Rml::TextureHandle >( create_block_texture( m_device, image ) ) : 0;

			const Rml::TextureHandle texture = GenerateTexture( { image.m_pixels.data( ), image.m_pixels.size( ) },
			                                                    { image.m_width, image.m_height } );

			return texture && nearest ? texture | nearest_bit : texture;
		}

		// a file of the theme.
		if( !read_image( source, image ) )
			return 0;

		texture_dimensions = { image.m_width, image.m_height };

		return GenerateTexture( { image.m_pixels.data( ), image.m_pixels.size( ) }, texture_dimensions );
	}

	Rml::TextureHandle D3d9RenderInterface::GenerateTexture( Rml::Span< const Rml::byte > source,
	                                                         Rml::Vector2i                source_dimensions ) {
		if( !m_device || source_dimensions.x <= 0 || source_dimensions.y <= 0 )
			return 0;

		if( source.size( ) < static_cast< std::size_t >( source_dimensions.x ) * source_dimensions.y * 4 )
			return 0;

		return reinterpret_cast< Rml::TextureHandle >(
		    create_texture( m_device, source.data( ), source_dimensions.x, source_dimensions.y ) );
	}

	void D3d9RenderInterface::ReleaseTexture( Rml::TextureHandle texture ) {
		// the backdrop's handle isn't a texture RmlUi owns.
		if( texture && texture != backdrop_handle( ) )
			texture_of( texture )->Release( );
	}

	// -- what RmlUi sets between draws --

	void D3d9RenderInterface::SetTransform( const Rml::Matrix4f* transform ) {
		if( !m_in_frame )
			return;

		// null goes back to plain screen space.
		m_transformed   = transform ? ui_transformed_projection( transform->data( ), m_projection ) : m_projection;
		m_transform_set = transform != nullptr;
		m_device->SetVertexShaderConstantF( 0, &m_transformed._11, 4 );
	}

	void D3d9RenderInterface::EnableClipMask( bool enable ) {
		// one bit for each of the four sides.
		if( m_device )
			m_device->SetRenderState( D3DRS_CLIPPLANEENABLE, enable ? 0xF : 0 );
	}

	void D3d9RenderInterface::RenderToClipMask( Rml::ClipMaskOperation operation, Rml::CompiledGeometryHandle handle,
	                                            Rml::Vector2f translation ) {
		const auto* geometry = reinterpret_cast< const geometry_t* >( handle );
		if( !m_in_frame || !geometry )
			return;

		RECT area = geometry->covers( translation );

		// shortcut: a mask inside another one keeps both only when they share a transform, enough while no tilted element
		// that clips holds another tilted one. a device has six planes, so more would need the stencil.
		const bool inside = operation == Rml::ClipMaskOperation::Intersect &&
		                    std::memcmp( &m_clip_transform, &m_transformed, sizeof( m_transformed ) ) == 0;
		if( inside )
			area = intersect( area, m_clip_area );

		m_clip_area      = area;
		m_clip_transform = m_transformed;

		const clip_planes_t planes = ui_clip_planes( area, m_transformed );
		for( std::size_t side = 0; side < planes.size( ); ++side )
			m_device->SetClipPlane( static_cast< DWORD >( side ), planes[ side ].data( ) );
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
}

#include "render_d3d9.h"

#include "ui_image.h"
#include "ui_images.h"
#include "ui_shaders.h"

#include <RmlUi/Core/Core.h>
#include <RmlUi/Core/Log.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <memory>
#include <utility>
#include <vector>

// RmlUi's renderer on a D3D9 device: the device, a frame, geometry and textures. Layers, the still and the backdrop,
// and the world overlay are in render_layers.cpp, render_backdrop.cpp and render_world.cpp.
namespace p2sr {
	namespace {
		constexpr DWORD vertex_format{ D3DFVF_XYZ | D3DFVF_DIFFUSE | D3DFVF_TEX1 };

		// what CompiledGeometryHandle points to.
		struct geometry_t {
			ComPtr< IDirect3DVertexBuffer9 > m_vertices;
			ComPtr< IDirect3DIndexBuffer9 >  m_indices;
			UINT                             m_vertex_count;
			UINT                             m_triangles;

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

			// red and blue change places, a whole pixel at a time: the compiler does several of those at once.
			for( std::int32_t y = 0; y < height; ++y ) {
				const std::uint8_t* source = rgba + static_cast< std::size_t >( y ) * width * 4;
				auto*               target = static_cast< std::uint8_t* >( locked.pBits ) +
				               static_cast< std::size_t >( y ) * locked.Pitch;

				for( std::int32_t x = 0; x < width; ++x ) {
					std::uint32_t pixel;
					std::memcpy( &pixel, source + x * 4, sizeof( pixel ) );

					pixel = ( pixel & 0xFF00FF00u ) | ( pixel >> 16 & 0xFFu ) | ( pixel & 0xFFu ) << 16;
					std::memcpy( target + x * 4, &pixel, sizeof( pixel ) );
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

		// an image file; the log says when it can't be read.
		bool read_image( const Rml::String& source, image_t& image ) {
			if( read_picture_file( source, image ) )
				return true;

			Rml::Log::Message(
			    Rml::Log::LT_WARNING,
			    "can't load image %s: it isn't there, or no PNG, TGA (uncompressed or RLE) or JPEG file",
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

	namespace {
		// RmlUi's largest box: a background, and a border with a colour of its own on each side.
		constexpr std::size_t most_box_vertices{ 20 };
		constexpr std::size_t most_box_indices{ 30 };

		// an edge between two vertices, by their index.
		struct edge_t {
			int m_from;
			int m_to;
		};

		// a picture and text say where in the picture each vertex is.
		bool textured( Rml::Span< const Rml::Vertex > vertices ) {
			return std::any_of( vertices.begin( ), vertices.end( ), [ &vertices ]( const Rml::Vertex& vertex ) {
				return vertex.tex_coord != vertices[ 0 ].tex_coord;
			} );
		}

		// the first vertex with the same place and colour stands for all of them.
		int shared_vertex( Rml::Span< const Rml::Vertex > vertices, int index ) {
			const Rml::Vertex& vertex = vertices[ index ];
			int                first  = 0;

			while( vertices[ first ].position != vertex.position || vertices[ first ].colour != vertex.colour )
				++first;

			return first;
		}

		// the triangles, all turned the same way and with their shared vertices; nothing for a gradient's.
		std::optional< std::vector< int > > plain_triangles( Rml::Span< const Rml::Vertex > vertices,
		                                                     Rml::Span< const int >         indices ) {
			std::vector< int > triangles;

			for( std::size_t index = 0; index + 2 < indices.size( ); index += 3 ) {
				const int first  = shared_vertex( vertices, indices[ index ] );
				int       second = shared_vertex( vertices, indices[ index + 1 ] );
				int       third  = shared_vertex( vertices, indices[ index + 2 ] );

				const Rml::ColourbPremultiplied colour = vertices[ first ].colour;
				if( vertices[ second ].colour != colour || vertices[ third ].colour != colour )
					return std::nullopt;

				const Rml::Vector2f to_second = vertices[ second ].position - vertices[ first ].position;
				const Rml::Vector2f to_third  = vertices[ third ].position - vertices[ first ].position;
				const float         turn      = to_second.x * to_third.y - to_second.y * to_third.x;

				if( turn < 0.0f )
					std::swap( second, third );

				// a border's side without a width covers nothing.
				if( turn != 0.0f )
					triangles.insert( triangles.end( ), { first, second, third } );
			}

			return triangles;
		}

		edge_t edge_from( const std::vector< int >& triangles, std::size_t index ) {
			return { triangles[ index ], triangles[ index % 3 == 2 ? index - 2 : index + 1 ] };
		}

		// a seam between two triangles is an edge of both, once in each direction.
		bool seam( const std::vector< int >& triangles, edge_t edge ) {
			for( std::size_t index = 0; index < triangles.size( ); ++index ) {
				const edge_t other = edge_from( triangles, index );
				if( other.m_from == edge.m_to && other.m_to == edge.m_from )
					return true;
			}

			return false;
		}

		// which way out of the shape is from its edge. zero for one that isn't straight across or down.
		Rml::Vector2f way_out( Rml::Vector2f along ) {
			if( along.x == 0.0f )
				return { along.y > 0.0f ? 1.0f : -1.0f, 0.0f };

			if( along.y == 0.0f )
				return { 0.0f, along.x > 0.0f ? -1.0f : 1.0f };

			return { };
		}
	}

	std::optional< soft_shape_t > soft_shape( Rml::Span< const Rml::Vertex > vertices, Rml::Span< const int > indices ) {
		if( vertices.size( ) > most_box_vertices || indices.size( ) > most_box_indices || textured( vertices ) )
			return std::nullopt;

		std::optional< std::vector< int > > triangles = plain_triangles( vertices, indices );
		if( !triangles || triangles->empty( ) )
			return std::nullopt;

		// the shape's own edges, and which way each vertex moves for them.
		std::vector< edge_t >        edges;
		std::vector< Rml::Vector2f > out( vertices.size( ) );
		float                        thinnest = 1.0f;

		for( std::size_t index = 0; index < triangles->size( ); ++index ) {
			const edge_t edge = edge_from( *triangles, index );
			if( seam( *triangles, edge ) )
				continue;

			const Rml::Vector2f along = vertices[ edge.m_to ].position - vertices[ edge.m_from ].position;
			const Rml::Vector2f way   = way_out( along );
			if( way == Rml::Vector2f{ } )
				return std::nullopt;

			for( const int corner : { edge.m_from, edge.m_to } ) {
				out[ corner ].x += out[ corner ].x == 0.0f ? way.x : 0.0f;
				out[ corner ].y += out[ corner ].y == 0.0f ? way.y : 0.0f;
			}

			thinnest = std::min( thinnest, along.Magnitude( ) );
			edges.push_back( edge );
		}

		soft_shape_t shape;
		shape.m_indices = std::move( *triangles );

		// the inside, where a line thinner than a pixel keeps its middle.
		for( std::size_t index = 0; index < vertices.size( ); ++index ) {
			Rml::Vertex vertex = vertices[ index ];
			vertex.position -= out[ index ] * ( thinnest * 0.5f );
			shape.m_vertices.push_back( vertex );
		}

		// what it fades to.
		for( std::size_t index = 0; index < vertices.size( ); ++index ) {
			Rml::Vertex vertex = vertices[ index ];
			vertex.position += out[ index ] * 0.5f;
			vertex.colour = Rml::ColourbPremultiplied( 0, 0 );
			shape.m_vertices.push_back( vertex );
		}

		// a strip along each edge.
		const int count = static_cast< int >( vertices.size( ) );

		for( const edge_t& edge : edges ) {
			const int from = edge.m_from + count;
			const int to   = edge.m_to + count;
			shape.m_indices.insert( shape.m_indices.end( ), { edge.m_from, from, to, edge.m_from, to, edge.m_to } );
		}

		return shape;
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

		// the game quits.
		if( !device )
			m_reader.stop( );
	}

	void D3d9RenderInterface::device_lost( ) noexcept {
		release_layers( );
		m_back_buffer.reset( );
		m_state_block.reset( );
		m_saved_target.reset( );
		m_saved_depth.reset( );
		m_vertex_shader.reset( );
		m_textured_shader.reset( );
		m_smooth_shader.reset( );
		m_tilted_shader.reset( );
		m_colour_shader.reset( );
		m_hidden_shader.reset( );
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
		    SUCCEEDED( m_device->CreatePixelShader( tokens( ui_smooth_shader ), m_smooth_shader.put( ) ) ) &&
		    SUCCEEDED( m_device->CreatePixelShader( tokens( ui_tilted_shader ), m_tilted_shader.put( ) ) ) &&
		    SUCCEEDED( m_device->CreatePixelShader( tokens( ui_colour_shader ), m_colour_shader.put( ) ) ) &&
		    SUCCEEDED( m_device->CreatePixelShader( tokens( ui_hidden_shader ), m_hidden_shader.put( ) ) ) )
			return true;

		// all or none.
		m_vertex_shader.reset( );
		m_textured_shader.reset( );
		m_smooth_shader.reset( );
		m_tilted_shader.reset( );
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

		// the game's own shader is set until now.
		m_shader = nullptr;
		set_shader( m_textured_shader.get( ) );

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
	}

	void D3d9RenderInterface::set_filter( D3DTEXTUREFILTERTYPE filter ) {
		m_device->SetSamplerState( 0, D3DSAMP_MINFILTER, filter );
		m_device->SetSamplerState( 0, D3DSAMP_MAGFILTER, filter );
	}

	void D3d9RenderInterface::set_shader( IDirect3DPixelShader9* shader ) {
		if( shader == m_shader )
			return;

		m_device->SetPixelShader( shader );
		m_shader = shader;
	}

	IDirect3DPixelShader9* D3d9RenderInterface::shader_for( Rml::TextureHandle texture ) const noexcept {
		// without a texture the vertex colour is used as is.
		if( texture == 0 )
			return m_colour_shader.get( );

		if( ( texture & smooth_bit ) != 0 )
			return m_smooth_shader.get( );

		// text and icons stay sharp in a tilt.
		const bool nearest = ( texture & nearest_bit ) != 0;

		return m_transform_set && !nearest ? m_tilted_shader.get( ) : m_textured_shader.get( );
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
		set_shader( texture ? m_textured_shader.get( ) : m_colour_shader.get( ) );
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

		const std::optional< soft_shape_t > soft = soft_shape( vertices, indices );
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

		m_device->SetTexture( 0, texture_of( texture ) );

		set_shader( shader_for( texture ) );

		// these two count in the texture's pixels.
		if( m_shader == m_smooth_shader.get( ) || m_shader == m_tilted_shader.get( ) ) {
			D3DSURFACE_DESC picture{ };
			texture_of( texture )->GetLevelDesc( 0, &picture );

			const float size[ 4 ]{ static_cast< float >( picture.Width ), static_cast< float >( picture.Height ) };
			m_device->SetPixelShaderConstantF( 0, size, 1 );
		}

		m_device->SetStreamSource( 0, geometry->m_vertices.get( ), 0, sizeof( ui_vertex_t ) );
		m_device->SetIndices( geometry->m_indices.get( ) );

		// a picture drawn nearest pixel, then filtered again for the rest.
		const bool nearest = ( texture & nearest_bit ) != 0;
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
		// a picture made at run time (ui_images.h).
		image_t image;
		bool    nearest{ };
		if( find_ui_image( source.c_str( ), image, &nearest ) ) {
			texture_dimensions = { image.m_shown_width ? image.m_shown_width : image.m_width, image.m_height };

			if( image.m_dxt1 ) {
				IDirect3DTexture9* blocks = m_device ? create_block_texture( m_device, image ) : nullptr;
				return blocks ? reinterpret_cast< Rml::TextureHandle >( blocks ) | smooth_bit : 0;
			}

			const Rml::TextureHandle texture = GenerateTexture( { image.m_pixels.data( ), image.m_pixels.size( ) },
			                                                    { image.m_width, image.m_height } );

			return texture && nearest ? texture | nearest_bit : texture;
		}

		// a file of the theme, which may be read already.
		if( !m_reader.take( source, image ) && !read_image( source, image ) )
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
		if( texture )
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

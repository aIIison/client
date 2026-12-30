#include "render_d3d9.h"

#include "overlay_shapes.h"

#include <algorithm>
#include <cmath>
#include <new>

// the renderer's part of the world overlay: its triangles over the picture, or against the scene's depth.
namespace p2sr {
	// -- over the picture --

	void D3d9RenderInterface::draw_shapes( const shape_vertex_t* vertices, std::size_t triangles,
	                                       Rml::TextureHandle texture, const screen_view_t* clip ) {
		if( !m_in_frame || !vertices || triangles == 0 )
			return;

		// with the texture, or the plain colours.
		const float no_offset[ 4 ]{ };
		m_device->SetVertexShaderConstantF( 4, no_offset, 1 );
		m_device->SetTexture( 0, texture_of( texture ) );
		m_device->SetPixelShader( texture ? m_textured_shader.get( ) : m_colour_shader.get( ) );
		m_textured = texture != 0;

		if( !clip ) {
			draw_triangles( vertices, triangles );
			return;
		}

		// kept to its split-screen view.
		const RECT area = intersect( view_rect( *clip ), m_scissor_enabled ? m_scissor : whole( ) );
		if( empty( area ) )
			return;

		m_device->SetScissorRect( &area );
		m_device->SetRenderState( D3DRS_SCISSORTESTENABLE, TRUE );
		draw_triangles( vertices, triangles );
		restore_scissor( );
	}

	RECT D3d9RenderInterface::view_rect( const screen_view_t& view ) noexcept {
		const float right  = view.m_x + view.m_width;
		const float bottom = view.m_y + view.m_height;

		RECT area{ };
		area.left   = static_cast< LONG >( std::lround( view.m_x ) );
		area.top    = static_cast< LONG >( std::lround( view.m_y ) );
		area.right  = static_cast< LONG >( std::lround( right ) );
		area.bottom = static_cast< LONG >( std::lround( bottom ) );

		return area;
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

	std::size_t D3d9RenderInterface::world_vertices( const shape_vertex_t* vertices, std::size_t triangles ) {
		if( !m_vertices )
			m_vertices.reset( new( std::nothrow ) ui_vertex_t[ ScreenLines::triangle_capacity * 3 ] );

		if( !m_vertices )
			return 0;

		// as many as it takes, premultiplied.
		triangles = std::min( triangles, ScreenLines::triangle_capacity );
		for( std::size_t index = 0; index < triangles * 3; ++index ) {
			const shape_vertex_t& vertex = vertices[ index ];
			ui_vertex_t&          out    = m_vertices[ index ];
			out.m_x                      = vertex.m_x;
			out.m_y                      = vertex.m_y;
			out.m_z                      = vertex.m_z;
			out.m_colour                 = line_colour( vertex.m_colour );
			out.m_u                      = vertex.m_u;
			out.m_v                      = vertex.m_v;
		}

		return triangles;
	}

	// -- against the scene's depth --

	scene_draw_t D3d9RenderInterface::draw_scene_shapes( const screen_frame_t& frame ) {
		if( !m_device || m_in_frame || !create_shaders( ) )
			return scene_draw_t::refused;

		// a split-screen view after the frame's first joins its picture.
		const bool later = frame.m_view > 1;
		if( !later )
			m_scene_cleared = false;

		if( frame.m_triangles == 0 ) {
			m_scene_shown = later && m_scene_shown;
			return scene_draw_t::empty;
		}

		// what is there to draw against, and a picture that goes with it.
		scene_t scene;

		if( !find_scene( frame, scene ) || !scene_target( scene ) || !save_state( ) )
			return scene_draw_t::refused;

		ComPtr< IDirect3DSurface9 > saved_target;
		m_device->GetRenderTarget( 0, saved_target.put( ) );

		// draw on our picture; a depth that isn't tested may not fit it.
		const bool unbind_depth = !scene.m_tested && scene.m_depth;
		m_device->SetRenderTarget( 0, m_scene_multisampled ? m_scene_multisampled.get( ) : m_scene_level.get( ) );

		if( unbind_depth )
			m_device->SetDepthStencilSurface( nullptr );

		set_ui_state( );
		m_device->SetTexture( 0, nullptr );
		clear_scene( frame.m_view != 0 ? &scene.m_area : nullptr );
		draw_scene_triangles( frame, scene.m_tested );

		if( m_scene_multisampled )
			m_device->StretchRect( m_scene_multisampled.get( ), nullptr, m_scene_level.get( ), nullptr, D3DTEXF_NONE );

		// the target first: setting it resets the viewport and scissor rect,
		// which the state block puts back.
		m_device->SetRenderTarget( 0, saved_target.get( ) );

		if( unbind_depth )
			m_device->SetDepthStencilSurface( scene.m_depth.get( ) );

		m_state_block->Apply( );
		m_scene_shown = true;

		return scene.m_tested ? scene_draw_t::tested : scene_draw_t::whole;
	}

	bool D3d9RenderInterface::find_scene( const screen_frame_t& frame, scene_t& scene ) {
		ComPtr< IDirect3DSurface9 > back_buffer;
		D3DSURFACE_DESC             back{ };
		D3DVIEWPORT9                viewport{ };

		if( FAILED( m_device->GetBackBuffer( 0, 0, D3DBACKBUFFER_TYPE_MONO, back_buffer.put( ) ) ) ||
		    FAILED( back_buffer->GetDesc( &back ) ) || FAILED( m_device->GetViewport( &viewport ) ) )
			return false;

		// one full-screen 3D view, or in split screen the view's own rect.
		const bool split = frame.m_view != 0;
		scene.m_width    = back.Width;
		scene.m_height   = back.Height;
		scene.m_area     = { 0, 0, static_cast< LONG >( back.Width ), static_cast< LONG >( back.Height ) };

		if( split )
			scene.m_area = view_rect( frame.m_area );

		// the depth bound now, if there is one.
		D3DSURFACE_DESC depth{ };

		if( FAILED( m_device->GetDepthStencilSurface( scene.m_depth.put( ) ) ) || !scene.m_depth ||
		    FAILED( scene.m_depth->GetDesc( &depth ) ) )
			scene.m_depth.reset( );

		// it is the scene's only when it covers the screen and the viewport the view.
		const RECT& area       = scene.m_area;
		const bool  same_place = static_cast< LONG >( viewport.X ) == area.left &&
		                        static_cast< LONG >( viewport.Y ) == area.top;
		const bool same_size = static_cast< LONG >( viewport.Width ) == area.right - area.left &&
		                       static_cast< LONG >( viewport.Height ) == area.bottom - area.top;
		const bool covers = depth.Width == back.Width && depth.Height == back.Height;
		scene.m_tested    = scene.m_depth && covers && same_place && same_size;

		// a target drawn with the depth takes its samples.
		if( scene.m_tested ) {
			scene.m_samples = depth.MultiSampleType;
			scene.m_quality = depth.MultiSampleQuality;

			return true;
		}

		// without it, the picture keeps the ones it has.
		if( m_scene_texture && m_scene_width == back.Width && m_scene_height == back.Height ) {
			scene.m_samples = m_scene_samples;
			scene.m_quality = m_scene_quality;
		}

		// only a split-screen view is drawn without the depth.
		return split;
	}

	bool D3d9RenderInterface::scene_target( const scene_t& scene ) {
		const bool same_size    = scene.m_width == m_scene_width && scene.m_height == m_scene_height;
		const bool same_samples = scene.m_samples == m_scene_samples && scene.m_quality == m_scene_quality;
		if( m_scene_texture && same_size && same_samples )
			return true;

		release_scene( );

		// what the frame composites.
		if( FAILED( m_device->CreateTexture( scene.m_width, scene.m_height, 1, D3DUSAGE_RENDERTARGET, D3DFMT_A8R8G8B8,
		                                     D3DPOOL_DEFAULT, m_scene_texture.put( ), nullptr ) ) ||
		    FAILED( m_scene_texture->GetSurfaceLevel( 0, m_scene_level.put( ) ) ) ) {
			release_scene( );
			return false;
		}

		// a render target drawn with a depth stencil must have its samples.
		if( scene.m_samples != D3DMULTISAMPLE_NONE &&
		    FAILED( m_device->CreateRenderTarget( scene.m_width, scene.m_height, D3DFMT_A8R8G8B8, scene.m_samples,
		                                          scene.m_quality, FALSE, m_scene_multisampled.put( ), nullptr ) ) ) {
			release_scene( );
			return false;
		}

		m_scene_width   = scene.m_width;
		m_scene_height  = scene.m_height;
		m_scene_samples = scene.m_samples;
		m_scene_quality = scene.m_quality;

		return true;
	}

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

		// the view then draws inside its rect only.
		if( inset ) {
			m_device->SetScissorRect( inset );
			m_device->SetRenderState( D3DRS_SCISSORTESTENABLE, TRUE );
		}
	}

	void D3d9RenderInterface::draw_scene_triangles( const screen_frame_t& frame, bool tested ) {
		const D3DMATRIX projection = ui_projection( static_cast< float >( m_scene_width ),
		                                            static_cast< float >( m_scene_height ) );
		const float     no_offset[ 4 ]{ };
		m_device->SetVertexShaderConstantF( 0, &projection._11, 4 );
		m_device->SetVertexShaderConstantF( 4, no_offset, 1 );

		// the dash in dp, as the world drawing's weights (world_draw.cpp).
		const float dp = overlay::dp( static_cast< float >( m_scene_height ) );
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

	void D3d9RenderInterface::composite_scene( ) {
		if( !m_in_frame || !m_scene_shown || !m_scene_texture )
			return;

		// a picture from before a resize is out of date.
		if( m_scene_width != static_cast< UINT >( m_width ) || m_scene_height != static_cast< UINT >( m_height ) )
			return;

		draw_texture_quad( m_scene_texture.get( ), opaque_white );
	}

	void D3d9RenderInterface::release_scene( ) noexcept {
		m_scene_multisampled.reset( );
		m_scene_level.reset( );
		m_scene_texture.reset( );
		m_scene_width  = 0;
		m_scene_height = 0;
		m_scene_shown  = false;
	}
}

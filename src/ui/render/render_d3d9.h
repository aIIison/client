#pragma once

#include "d3d9_api.h"
#include "screen_lines.h"

#include <RmlUi/Core/RenderInterface.h>

#include <array>
#include <cstdint>
#include <memory>

namespace p2sr {
	// one vertex as the fixed-function pipeline reads it.
	struct ui_vertex_t {
		float    m_x;
		float    m_y;
		float    m_z;
		D3DCOLOR m_colour;  // premultiplied ARGB
		float    m_u;
		float    m_v;
	};

	// RmlUi's premultiplied RGBA colour to D3D9's ARGB.
	inline D3DCOLOR to_d3d_colour( std::uint8_t red, std::uint8_t green, std::uint8_t blue,
	                               std::uint8_t alpha ) noexcept {
		return ( static_cast< D3DCOLOR >( alpha ) << 24 ) | ( static_cast< D3DCOLOR >( red ) << 16 ) |
		       ( static_cast< D3DCOLOR >( green ) << 8 ) | blue;
	}

	// a world drawing colour (straight 0xAARRGGBB, shape_vertex_t) as D3D9's
	// premultiplied ARGB.
	inline D3DCOLOR line_colour( std::uint32_t colour ) noexcept {
		const std::uint32_t alpha   = colour >> 24;
		const auto          channel = [ alpha ]( std::uint32_t value ) {
            return static_cast< std::uint8_t >( ( value & 0xFFu ) * alpha / 255u );
		};

		return to_d3d_colour( channel( colour >> 16 ), channel( colour >> 8 ), channel( colour ),
		                      static_cast< std::uint8_t >( alpha ) );
	}

	// the orthographic projection for a target of width x height pixels, with
	// D3D9's half-pixel offset, row-major as D3DMATRIX stores it.
	D3DMATRIX ui_projection( float width, float height ) noexcept;

	// projection after an RmlUi transform (16 floats, RmlUi's column-major
	// storage): what the vertex shader takes while an element is transformed.
	D3DMATRIX ui_transformed_projection( const float* transform, const D3DMATRIX& projection ) noexcept;

	// RmlUi's render interface on a D3D9 device: on DXVK in the game, on the
	// system's D3D9 in ui_sandbox. its few small shaders are precompiled into
	// ui_shaders.h from shaders/ui.hlsl. buffers and textures live in the
	// managed pool and survive Reset; only the state block is recreated.
	// every call is on the thread that presents.
	class D3d9RenderInterface final : public Rml::RenderInterface {
	public:
		~D3d9RenderInterface( ) override;
		D3d9RenderInterface( )                                       = default;
		D3d9RenderInterface( const D3d9RenderInterface& )            = delete;
		D3d9RenderInterface& operator=( const D3d9RenderInterface& ) = delete;

		// the device to draw on. resources made for another device are
		// released first.
		void set_device( IDirect3DDevice9* device ) noexcept;

		IDirect3DDevice9* device( ) const noexcept {
			return m_device;
		}

		// save the game's state and set ours, drawing to the back buffer of
		// width x height pixels. false when the device can't take a draw
		// now; end_frame must not be called then.
		bool begin_frame( std::int32_t width, std::int32_t height );
		void end_frame( );

		// the world overlay's triangles between begin_frame and
		// end_frame, in back buffer pixels over everything: the texture (0
		// for none) modulated by their colours, m_u and m_v its coordinates.
		// the vertices go through a buffer made once. clip: only inside that
		// rect (a split-screen view); null for anywhere.
		void draw_shapes( const shape_vertex_t* vertices, std::size_t triangles, Rml::TextureHandle texture,
		                  const screen_view_t* clip = nullptr );

		// the world overlay against the scene's depth, outside a
		// frame, on the thread that renders, where the 3D view ended: the
		// frame's triangles go into a picture of their own, tested against
		// the depth stencil bound now. What the depth hides is drawn dimmed
		// with dashed edges (overlay::hidden_fill and the rest), the rest as
		// draw_shapes draws it. The game's state and targets are put back.
		// One view: false, with nothing drawn, when the bound depth isn't the
		// back buffer's size or the viewport doesn't cover it. A split-screen
		// view's frame is kept to its rect and joins the picture of
		// the frame's earlier view; where the depth or viewport doesn't match
		// the rect it is drawn without the depth.
		bool draw_scene_shapes( const screen_frame_t& frame );

		// between begin_frame and end_frame: the last draw_scene_shapes'
		// picture over the back buffer. nothing when it drew no triangles.
		void composite_scene( );

		// before IDirect3DDevice9::Reset: drop default-pool objects.
		void device_lost( ) noexcept;

		// the process is ending: from now on, check that DXVK is still loaded
		// before releasing its objects. until then nothing is checked, so a
		// live game pays nothing per frame.
		void set_shutting_down( ) noexcept {
			m_shutting_down = true;
		}

		// the game's frame behind a screen, blurred: an image source a
		// document's decorator names, e.g. the pause menu's
		// "decorator: image( /p2sr/backdrop fill )". It shows the last
		// capture_backdrop( ), or nothing until one succeeded.
		static constexpr const char* backdrop_source{ "/p2sr/backdrop" };

		// right after begin_frame, before anything is drawn: copy the back
		// buffer at a quarter of its size and blur it in a few passes, then
		// go back to drawing on the back buffer. The work runs once per call,
		// never per frame. false when the device refused a step; the backdrop
		// then shows nothing. A fading screen's layer (p2sr_fade) carries the
		// backdrop with the rest of its document, so it fades with it.
		bool capture_backdrop( );

		// free the backdrop's textures.
		void release_backdrop( ) noexcept;

		// a still of what was on screen: between begin_frame and
		// end_frame, the frame last presented, read back from the swap
		// chain's front buffer, for a screen that fades in over it (a load's
		// first frames under it are the engine's, not the game). about a
		// millisecond at 720p; the texture is the back buffer's size and
		// lives until release_still. false when the device refused a step.
		bool capture_still( );

		// between begin_frame and end_frame: the last capture_still over the
		// whole back buffer, opaque. nothing without one at this size.
		void draw_still( );

		void release_still( ) noexcept;

		// whether the backdrop holds a capture (for the game test's probe).
		bool backdrop_ready( ) const noexcept {
			return m_backdrop_ready;
		}

		// the filter a fading screen's document carries: its layer is
		// composited with the opacity this source gives for the document,
		// read on every frame it is drawn. without a source it is opaque.
		static constexpr const char* fade_filter{ "p2sr_fade" };
		using fade_fn_t = float ( * )( void* context, const void* document );
		void set_fade_source( fade_fn_t fade, void* context ) noexcept {
			m_fade         = fade;
			m_fade_context = context;
		}

		// Rml::RenderInterface
		Rml::CompiledGeometryHandle CompileGeometry( Rml::Span< const Rml::Vertex > vertices,
		                                             Rml::Span< const int >         indices ) override;
		void                        RenderGeometry( Rml::CompiledGeometryHandle geometry, Rml::Vector2f translation,
		                                            Rml::TextureHandle texture ) override;
		void                        ReleaseGeometry( Rml::CompiledGeometryHandle geometry ) override;
		Rml::TextureHandle LoadTexture( Rml::Vector2i& texture_dimensions, const Rml::String& source ) override;
		Rml::TextureHandle GenerateTexture( Rml::Span< const Rml::byte > source,
		                                    Rml::Vector2i                source_dimensions ) override;
		void               ReleaseTexture( Rml::TextureHandle texture ) override;
		void               EnableScissorRegion( bool enable ) override;
		void               SetScissorRegion( Rml::Rectanglei region ) override;

		// transformed elements (the menu backgrounds' slow pan and zoom).
		// clip masks aren't drawn, so a transformed element isn't clipped
		// by an ancestor's overflow.
		void SetTransform( const Rml::Matrix4f* transform ) override;

		// layers, for filters: a fading screen (p2sr_fade) and opacity( ).
		// other filters are not compiled, so RmlUi draws those elements
		// without them. a layer is a render target texture the size of the
		// back buffer, made on first use and kept until a Reset or a resize;
		// past max_layers deep, or if one can't be made, the content is
		// drawn straight into the layer below.
		Rml::LayerHandle PushLayer( ) override;
		void CompositeLayers( Rml::LayerHandle source, Rml::LayerHandle destination, Rml::BlendMode blend_mode,
		                      Rml::Span< const Rml::CompiledFilterHandle > filters ) override;
		void PopLayer( ) override;
		Rml::CompiledFilterHandle CompileFilter( const Rml::String& name, const Rml::Dictionary& parameters ) override;
		void                      ReleaseFilter( Rml::CompiledFilterHandle filter ) override;

		static constexpr std::size_t max_layers{ 4 };

	private:
		struct layer_t {
			com_ptr< IDirect3DTexture9 > m_texture;
			com_ptr< IDirect3DSurface9 > m_surface;
			RECT                         m_drawn{ };  // what was drawn on since it was cleared; empty for nothing
		};

		// draw to a layer (0 the back buffer); the scissor rect is set again,
		// since a new render target resets it.
		void             set_target( Rml::LayerHandle layer );
		Rml::LayerHandle top_layer( ) const noexcept;
		void             release_layers( ) noexcept;

		// the back buffer's rect, the overlap of two rects (empty when they
		// don't overlap), a view's rect and area added to what a layer was
		// drawn on.
		RECT        whole( ) const noexcept;
		static RECT intersect( const RECT& a, const RECT& b ) noexcept;
		static RECT view_rect( const screen_view_t& view ) noexcept;
		void        mark_drawn( Rml::LayerHandle layer, const RECT& area ) noexcept;

		// the UI's shaders, made once per device; false if the device refuses.
		bool create_shaders( );

		// the states every UI draw starts from: the UI's shaders, blending
		// premultiplied colour, no depth, culling, stencil, fog or clip planes.
		void set_ui_state( );

		// the world overlay's triangles as they are, in as many draws as
		// m_vertices takes.
		void draw_triangles( const shape_vertex_t* vertices, std::size_t triangles );

		// texture over the whole back buffer, one texel per pixel, modulated
		// by colour, with the blending set now.
		void draw_texture_quad( IDirect3DTexture9* texture, D3DCOLOR colour );

		// the world overlay's own picture for a width x height back buffer
		// whose depth has samples; false if it can't be made.
		bool scene_target( UINT width, UINT height, D3DMULTISAMPLE_TYPE samples, DWORD quality );
		void release_scene( ) noexcept;
		bool backdrop_textures( );
		bool shrink_back_buffer( IDirect3DSurface9* target );
		void clear_scene( const RECT* inset );
		void draw_scene_triangles( const screen_frame_t& frame, bool tested );

		// the world overlay's vertices in the device's format, into
		// m_vertices (made on first use): how many triangles fit.
		std::size_t world_vertices( const shape_vertex_t* vertices, std::size_t triangles );

		// whether the module that made the device (DXVK's d3d9) is still
		// loaded. at process exit the game unloads it before the client's
		// static objects are destroyed; its objects are gone then. only
		// looked up once set_shutting_down( ) was called.
		bool device_alive( ) const noexcept;

		// one blur pass: source drawn four times into target, each offset
		// diagonally by offset texels and sampled bilinearly, so each pass
		// averages 16 texels.
		void blur_pass( IDirect3DTexture9* source, IDirect3DTexture9* target, float offset );

		// a texture's handle with its lowest bit set draws nearest pixel (a
		// picture added so, ui_images.h): textures are aligned, so the
		// bit is free.
		static constexpr Rml::TextureHandle nearest_bit{ 1 };
		static IDirect3DTexture9*           texture_of( Rml::TextureHandle handle ) noexcept {
            return reinterpret_cast< IDirect3DTexture9* >( handle & ~nearest_bit );
		}

		// the handle RmlUi holds for the backdrop: this object's address,
		// never a texture, so it stays valid while the texture is remade.
		Rml::TextureHandle backdrop_handle( ) const noexcept {
			return reinterpret_cast< Rml::TextureHandle >( this );
		}

		IDirect3DDevice9*                 m_device{ };
		com_ptr< IDirect3DStateBlock9 >   m_state_block;
		com_ptr< IDirect3DSurface9 >      m_saved_target;
		com_ptr< IDirect3DSurface9 >      m_saved_depth;
		com_ptr< IDirect3DVertexShader9 > m_vertex_shader;
		com_ptr< IDirect3DPixelShader9 >  m_textured_shader;
		com_ptr< IDirect3DPixelShader9 >  m_colour_shader;
		com_ptr< IDirect3DPixelShader9 >  m_hidden_shader;
		D3DMATRIX                         m_projection{ };   // this frame's, without a transform
		D3DMATRIX                         m_transformed{ };  // what the vertex shader has now
		RECT                              m_scissor{ };
		bool                              m_scissor_enabled{ };  // RmlUi's scissor region is on
		bool                              m_transform_set{ };    // RmlUi's transform isn't the identity
		std::int32_t                      m_width{ };
		std::int32_t                      m_height{ };
		com_ptr< IDirect3DSurface9 >      m_back_buffer;  // during a frame

		// layer k (1-based) draws to m_layers[ k - 1 ]; m_stack holds the
		// pushed layers' handles, which repeat one below when a layer
		// couldn't be made.
		std::array< layer_t, max_layers >          m_layers;
		std::array< Rml::LayerHandle, max_layers > m_stack{ };
		std::size_t                                m_depth{ };  // layers pushed, past max_layers too

		fade_fn_t                        m_fade{ };
		void*                            m_fade_context{ };
		bool                             m_in_frame{ };
		bool                             m_textured{ true };
		bool                             m_shutting_down{ };
		std::unique_ptr< ui_vertex_t[] > m_vertices;  // 3 per triangle, ScreenLines::triangle_capacity triangles

		// the backdrop: two render targets the passes go back and forth
		// between (the result ends in the second), and a full-size copy for a
		// multisampled back buffer, which can't be scaled directly.
		com_ptr< IDirect3DTexture9 > m_backdrop[ 2 ];
		com_ptr< IDirect3DSurface9 > m_backdrop_resolve;
		std::int32_t                 m_backdrop_width{ };
		std::int32_t                 m_backdrop_height{ };
		bool                         m_backdrop_ready{ };

		// the still: the back buffer's size.
		com_ptr< IDirect3DTexture9 > m_still;
		std::int32_t                 m_still_width{ };
		std::int32_t                 m_still_height{ };
		bool                         m_still_ready{ };

		// the world overlay drawn against the scene's depth: a texture the
		// size of the back buffer and, when the depth is multisampled, a
		// target with its samples, resolved into the texture.
		com_ptr< IDirect3DTexture9 > m_scene_texture;
		com_ptr< IDirect3DSurface9 > m_scene_level;         // the texture's surface
		com_ptr< IDirect3DSurface9 > m_scene_multisampled;  // or null
		UINT                         m_scene_width{ };
		UINT                         m_scene_height{ };
		D3DMULTISAMPLE_TYPE          m_scene_samples{ };
		DWORD                        m_scene_quality{ };
		bool                         m_scene_shown{ };    // the texture holds triangles to composite
		bool                         m_scene_cleared{ };  // split screen: an earlier view of this frame cleared it
	};
}

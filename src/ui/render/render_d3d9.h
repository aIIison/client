#pragma once

#include "d3d9_api.h"
#include "picture_reader.h"
#include "picture_upload.h"
#include "screen_lines.h"

#include <RmlUi/Core/RenderInterface.h>

#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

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
	constexpr D3DCOLOR to_d3d_colour( std::uint8_t red, std::uint8_t green, std::uint8_t blue,
	                                  std::uint8_t alpha ) noexcept {
		return ( static_cast< D3DCOLOR >( alpha ) << 24 ) | ( static_cast< D3DCOLOR >( red ) << 16 ) |
		       ( static_cast< D3DCOLOR >( green ) << 8 ) | blue;
	}

	// a world drawing colour (straight 0xAARRGGBB, shape_vertex_t) as D3D9's
	// premultiplied ARGB.
	inline D3DCOLOR line_colour( std::uint32_t colour ) noexcept {
		const std::uint32_t alpha = colour >> 24;
		const std::uint32_t red   = ( ( colour >> 16 ) & 0xFFu ) * alpha / 255u;
		const std::uint32_t green = ( ( colour >> 8 ) & 0xFFu ) * alpha / 255u;
		const std::uint32_t blue  = ( colour & 0xFFu ) * alpha / 255u;

		return to_d3d_colour( static_cast< std::uint8_t >( red ), static_cast< std::uint8_t >( green ),
		                      static_cast< std::uint8_t >( blue ), static_cast< std::uint8_t >( alpha ) );
	}

	// the orthographic projection for a target of width x height pixels, with
	// D3D9's half-pixel offset, row-major as D3DMATRIX stores it.
	D3DMATRIX ui_projection( float width, float height ) noexcept;

	// projection after an RmlUi transform (16 floats, RmlUi's column-major
	// storage): what the vertex shader takes while an element is transformed.
	D3DMATRIX ui_transformed_projection( const float* transform, const D3DMATRIX& projection ) noexcept;

	// the clip plane along each side of an area drawn with a transformed projection; what lies inside all four is
	// inside the area, however it is turned.
	using clip_planes_t = std::array< std::array< float, 4 >, 4 >;
	clip_planes_t ui_clip_planes( const RECT& area, const D3DMATRIX& projection ) noexcept;

	// a box, a border or both, whose edges fade over one pixel, so they stay smooth on a tilted element. on whole pixels
	// it covers exactly the pixels the plain shape did.
	struct soft_shape_t {
		std::vector< Rml::Vertex > m_vertices;  // the shape's half a pixel further in, then half a pixel further out and unseen
		std::vector< int >         m_indices;
	};

	// nothing for any other shape: a picture, text, a round corner or a gradient.
	std::optional< soft_shape_t > soft_shape( Rml::Span< const Rml::Vertex > vertices, Rml::Span< const int > indices );

	// RmlUi's render interface on a D3D9 device: on DXVK in the game, on the system's D3D9 in ui_sandbox. its few
	// small shaders are precompiled into ui_shaders.h from shaders/ui.hlsl. buffers and textures live in the managed
	// pool and survive Reset; only the state block and the large pictures are made again. every call is on the thread that presents.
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

		// what reads large pictures before a document shows them.
		PictureReader& reader( ) noexcept {
			return m_reader;
		}

		// before a frame: the next piece of a picture that was read, for the graphics card.
		void send_picture_piece( ) {
			if( m_device )
				m_upload.send_piece( m_device, m_reader );
		}

		// between begin_frame and end_frame: the screens' dark background over everything drawn so far, this opaque.
		void draw_shade( float opacity );

		// the world overlay's triangles between begin_frame and end_frame, in back buffer pixels over everything: the
		// texture (0 for none) modulated by their colours, m_u and m_v its coordinates. the vertices go through a
		// buffer made once. clip: only inside that rect (a split-screen view); null for anywhere.
		void draw_shapes( const shape_vertex_t* vertices, std::size_t triangles, Rml::TextureHandle texture,
		                  const screen_view_t* clip = nullptr );

		// the world overlay against the scene's depth, where the 3D view ended, into a picture of its own; what the
		// depth hides is dimmed with dashed edges. the game's state is put back. false, with nothing drawn, when the
		// depth or the viewport doesn't cover the view. a split-screen view is drawn without the depth.
		scene_draw_t draw_scene_shapes( const screen_frame_t& frame );

		// between begin_frame and end_frame: the last draw_scene_shapes'
		// picture over the back buffer. nothing when it drew no triangles.
		void composite_scene( );

		// before IDirect3DDevice9::Reset: drop default-pool objects.
		void device_lost( ) noexcept;

		// a still of what was on screen, between begin_frame and end_frame: the frame last presented, for a screen that
		// fades in over it. about a millisecond at 720p; the texture is the back buffer's size and lives until
		// release_still. false when the device refused a step.
		bool capture_still( );

		// between begin_frame and end_frame: the last capture_still over the
		// whole back buffer, opaque. nothing without one at this size.
		void draw_still( );

		void release_still( ) noexcept;

		// the game's picture held on screen (Ui::hold_picture), between begin_frame and end_frame: copied from the back
		// buffer before anything of ours is drawn, then drawn over the whole of it.
		void copy_picture( );
		void draw_picture( float opacity );
		void release_picture( ) noexcept;

		// the filter a fading screen's document carries: its layer is
		// composited with the opacity this source gives for the document,
		// read on every frame it is drawn. without a source it is opaque.
		static constexpr const char* fade_filter{ "p2sr_fade" };
		using fade_fn_t = float ( * )( void* context, const void* document );
		void set_fade_source( fade_fn_t fade, void* context ) noexcept {
			m_fade         = fade;
			m_fade_context = context;
		}

		// Rml::RenderInterface.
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
		void SetTransform( const Rml::Matrix4f* transform ) override;

		// what cuts off a transformed element's overflow, where the scissor rect can't: the area of the mask's geometry,
		// as clip planes.
		void EnableClipMask( bool enable ) override;
		void RenderToClipMask( Rml::ClipMaskOperation operation, Rml::CompiledGeometryHandle geometry,
		                       Rml::Vector2f translation ) override;

		// layers, for filters: a fading screen (p2sr_fade) and opacity( ). a layer is a render target texture the size
		// of the back buffer, made on first use and kept until a Reset or a resize; past max_layers deep, or if one
		// can't be made, the content is drawn straight into the layer below.
		Rml::LayerHandle          PushLayer( ) override;
		void                      CompositeLayers( Rml::LayerHandle source, Rml::LayerHandle destination, Rml::BlendMode blend_mode,
		                                           Rml::Span< const Rml::CompiledFilterHandle > filters ) override;
		void                      PopLayer( ) override;
		Rml::CompiledFilterHandle CompileFilter( const Rml::String& name, const Rml::Dictionary& parameters ) override;
		void                      ReleaseFilter( Rml::CompiledFilterHandle filter ) override;

		static constexpr std::size_t max_layers{ 4 };

		// modulates a texture into itself.
		static constexpr D3DCOLOR opaque_white{ to_d3d_colour( 255, 255, 255, 255 ) };

	private:
		struct layer_t {
			ComPtr< IDirect3DTexture9 > m_texture;
			ComPtr< IDirect3DSurface9 > m_surface;
			RECT                        m_drawn{ };  // what was drawn on since it was cleared; empty for nothing
		};

		// what a world overlay's view is drawn against (render_world.cpp).
		struct scene_t {
			UINT m_width{ };
			UINT m_height{ };
			RECT m_area{ };  // the view's part of the screen

			// the depth stencil bound now, or null, and whether it is this view's.
			ComPtr< IDirect3DSurface9 > m_depth;
			bool                        m_tested{ };

			// what our own picture has to be made with.
			D3DMULTISAMPLE_TYPE m_samples{ D3DMULTISAMPLE_NONE };
			DWORD               m_quality{ };
		};

		// the UI's shaders, made once per device; false if the device refuses.
		bool create_shaders( );

		// the game's state into the state block; false if the device refuses.
		bool save_state( );

		// the states every UI draw starts from: the UI's shaders, blending
		// premultiplied colour, no depth, culling, stencil, fog or clip planes.
		void set_ui_state( );
		void set_viewport( std::int32_t width, std::int32_t height );
		void set_filter( D3DTEXTUREFILTERTYPE filter );

		// sets a pixel shader, unless it is the one set already.
		void set_shader( IDirect3DPixelShader9* shader );

		// what RmlUi's geometry is drawn with, by its texture and whether it stands tilted.
		IDirect3DPixelShader9* shader_for( Rml::TextureHandle texture ) const noexcept;

		// RmlUi's scissor region again, after a draw with one of its own.
		void restore_scissor( );

		// texture over the whole back buffer, one texel per pixel, modulated
		// by colour, with the blending set now. null: the colour alone.
		void draw_texture_quad( IDirect3DTexture9* texture, D3DCOLOR colour );

		// the back buffer's rect, and the overlap of two rects (zeros when they don't overlap).
		RECT        whole( ) const noexcept;
		static RECT intersect( const RECT& a, const RECT& b ) noexcept;
		static bool empty( const RECT& area ) noexcept {
			return area.right <= area.left || area.bottom <= area.top;
		}

		// render_layers.cpp

		// draw to a layer (0 the back buffer); the scissor rect is set again,
		// since a new render target resets it.
		void             set_target( Rml::LayerHandle layer );
		Rml::LayerHandle top_layer( ) const noexcept;

		// its texture, made on first use; false if the device refuses.
		bool make_layer( layer_t& layer );
		void clear_layer( layer_t& layer );
		void draw_layer( Rml::LayerHandle layer, const RECT& area, float opacity, bool replace );
		void mark_drawn( Rml::LayerHandle layer, const RECT& area ) noexcept;
		void release_layers( ) noexcept;

		// all the filters' opacity together, 0 to 1.
		float opacity_of( Rml::Span< const Rml::CompiledFilterHandle > filters ) const;

		// render_backdrop.cpp

		// their textures, made again after a resize; false if the device refuses.
		bool still_texture( );

		// render_world.cpp

		static RECT view_rect( const screen_view_t& view ) noexcept;

		// triangles as they are, in as many draws as m_vertices takes.
		void draw_triangles( const shape_vertex_t* vertices, std::size_t triangles );

		// vertices in the device's format, into m_vertices (made on first use):
		// how many triangles fit.
		std::size_t world_vertices( const shape_vertex_t* vertices, std::size_t triangles );

		// what the frame's view is drawn against; false when it can't be drawn.
		bool find_scene( const screen_frame_t& frame, scene_t& scene );

		// our own picture for it, kept while it fits; false if it can't be made.
		bool scene_target( const scene_t& scene );

		// inset: a split-screen view's own rect, which it then draws in; null for the whole screen.
		void clear_scene( const RECT* inset );
		void draw_scene_triangles( const screen_frame_t& frame, bool tested );
		void release_scene( ) noexcept;
		void release_pictures( );

		// a picture drawn nearest pixel (ui_images.h) has its handle's lowest bit set, which is free as textures are aligned.
		static constexpr Rml::TextureHandle nearest_bit{ 1 };
		static IDirect3DTexture9*           texture_of( Rml::TextureHandle handle ) noexcept {
            return reinterpret_cast< IDirect3DTexture9* >( handle & ~nearest_bit );
		}

		IDirect3DDevice9* m_device{ };
		PictureReader     m_reader;
		PictureUpload     m_upload;

		// the pictures that came through m_upload and RmlUi has now.
		struct loaded_picture_t {
			Rml::TextureHandle m_handle;
			std::string        m_file;
		};
		std::vector< loaded_picture_t > m_pictures;

		// the game's state and targets during a frame.
		ComPtr< IDirect3DStateBlock9 > m_state_block;
		ComPtr< IDirect3DSurface9 >    m_saved_target;
		ComPtr< IDirect3DSurface9 >    m_saved_depth;

		ComPtr< IDirect3DVertexShader9 > m_vertex_shader;
		ComPtr< IDirect3DPixelShader9 >  m_textured_shader;
		ComPtr< IDirect3DPixelShader9 >  m_tilted_shader;
		ComPtr< IDirect3DPixelShader9 >  m_colour_shader;
		ComPtr< IDirect3DPixelShader9 >  m_hidden_shader;

		// the frame: its back buffer, and what RmlUi set.
		bool                        m_in_frame{ };
		ComPtr< IDirect3DSurface9 > m_back_buffer;
		std::int32_t                m_width{ };
		std::int32_t                m_height{ };
		D3DMATRIX                   m_projection{ };     // without a transform
		D3DMATRIX                   m_transformed{ };    // what the vertex shader has now
		bool                        m_transform_set{ };  // RmlUi's transform isn't the identity
		RECT                        m_scissor{ };
		bool                        m_scissor_enabled{ };
		RECT                        m_clip_area{ };  // the clip mask, and the matrix it was drawn with
		D3DMATRIX                   m_clip_transform{ };
		IDirect3DPixelShader9*      m_shader{ };  // the pixel shader that is set

		// layer k (1-based) draws to m_layers[ k - 1 ]; m_stack holds the
		// pushed layers' handles, which repeat one below when a layer
		// couldn't be made.
		std::array< layer_t, max_layers >          m_layers;
		std::array< Rml::LayerHandle, max_layers > m_stack{ };
		std::size_t                                m_depth{ };  // layers pushed, past max_layers too

		// what a fading screen's opacity comes from.
		fade_fn_t m_fade{ };
		void*     m_fade_context{ };

		// the still: the back buffer's size.
		ComPtr< IDirect3DTexture9 > m_still;
		std::int32_t                m_still_width{ };
		std::int32_t                m_still_height{ };
		bool                        m_still_ready{ };

		// the picture held on screen, at the back buffer's size.
		ComPtr< IDirect3DTexture9 > m_picture;

		// the world overlay's triangles on their way to the device: 3 vertices
		// each, ScreenLines::triangle_capacity triangles.
		std::unique_ptr< ui_vertex_t[] > m_vertices;

		// the world overlay drawn against the scene's depth: a texture the
		// size of the back buffer and, when the depth is multisampled, a
		// target with its samples, resolved into the texture.
		ComPtr< IDirect3DTexture9 > m_scene_texture;
		ComPtr< IDirect3DSurface9 > m_scene_level;         // the texture's surface
		ComPtr< IDirect3DSurface9 > m_scene_multisampled;  // or null
		UINT                        m_scene_width{ };
		UINT                        m_scene_height{ };
		D3DMULTISAMPLE_TYPE         m_scene_samples{ };
		DWORD                       m_scene_quality{ };
		bool                        m_scene_shown{ };    // the texture holds triangles to composite
		bool                        m_scene_cleared{ };  // split screen: an earlier view of this frame cleared it
	};
}

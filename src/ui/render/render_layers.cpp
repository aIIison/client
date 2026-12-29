#include "render_d3d9.h"

#include <RmlUi/Core/Core.h>

#include <algorithm>
#include <cmath>

// the renderer's layers: what a fading screen or an element with opacity is drawn on before it joins the frame.
namespace p2sr {
	namespace {
		// what CompiledFilterHandle points to: a fixed opacity, or a fading
		// document's, asked for when it is drawn.
		struct filter_t {
			float       m_opacity;
			const void* m_document;
		};
	}

	// -- filters --

	Rml::CompiledFilterHandle D3d9RenderInterface::CompileFilter( const Rml::String&     name,
	                                                              const Rml::Dictionary& parameters ) {
		const bool fade  = name == fade_filter;
		const auto value = parameters.find( fade ? "document" : "value" );
		if( value == parameters.end( ) )
			return 0;

		// RmlUi draws an element with any other filter without it.
		if( !fade && name != "opacity" )
			return 0;

		filter_t filter{ 1.0f, nullptr };

		if( fade )
			filter.m_document = value->second.Get< void* >( );
		else
			filter.m_opacity = value->second.Get< float >( );

		// RmlUi keeps it until ReleaseFilter.
		return reinterpret_cast< Rml::CompiledFilterHandle >( new filter_t{ filter } );
	}

	void D3d9RenderInterface::ReleaseFilter( Rml::CompiledFilterHandle filter ) {
		delete reinterpret_cast< filter_t* >( filter );
	}

	float D3d9RenderInterface::opacity_of( Rml::Span< const Rml::CompiledFilterHandle > filters ) const {
		float opacity = 1.0f;

		for( const Rml::CompiledFilterHandle handle : filters ) {
			const auto* filter = reinterpret_cast< const filter_t* >( handle );
			if( !filter )
				continue;

			// a fading document is asked how far it is.
			if( !filter->m_document )
				opacity *= filter->m_opacity;
			else if( m_fade )
				opacity *= m_fade( m_fade_context, filter->m_document );
		}

		return std::clamp( opacity, 0.0f, 1.0f );
	}

	// -- layers --

	Rml::LayerHandle D3d9RenderInterface::PushLayer( ) {
		// without a layer of its own the content goes straight into the one below.
		Rml::LayerHandle layer = top_layer( );

		if( m_in_frame && m_depth < max_layers && make_layer( m_layers[ m_depth ] ) ) {
			layer = static_cast< Rml::LayerHandle >( m_depth + 1 );
			set_target( layer );
			clear_layer( m_layers[ m_depth ] );
		}

		if( m_depth < max_layers )
			m_stack[ m_depth ] = layer;

		++m_depth;

		return layer;
	}

	bool D3d9RenderInterface::make_layer( layer_t& layer ) {
		if( !layer.m_texture &&
		    SUCCEEDED( m_device->CreateTexture( static_cast< UINT >( m_width ), static_cast< UINT >( m_height ), 1,
		                                        D3DUSAGE_RENDERTARGET, D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT,
		                                        layer.m_texture.put( ), nullptr ) ) ) {
			layer.m_texture->GetSurfaceLevel( 0, layer.m_surface.put( ) );
			layer.m_drawn = whole( );  // what a new texture holds is undefined
		}

		return static_cast< bool >( layer.m_surface );
	}

	void D3d9RenderInterface::clear_layer( layer_t& layer ) {
		// only what its last use drew on is cleared: a faded HUD element covers
		// a corner of the screen, not all of it.
		if( empty( layer.m_drawn ) )
			return;

		// Clear ignores the scissor rect on some drivers, so the area is given
		// as the clear's rect.
		DWORD scissor{ };
		m_device->GetRenderState( D3DRS_SCISSORTESTENABLE, &scissor );
		m_device->SetRenderState( D3DRS_SCISSORTESTENABLE, FALSE );

		const D3DRECT area{ layer.m_drawn.left, layer.m_drawn.top, layer.m_drawn.right, layer.m_drawn.bottom };
		m_device->Clear( 1, &area, D3DCLEAR_TARGET, 0, 0.0f, 0 );
		m_device->SetRenderState( D3DRS_SCISSORTESTENABLE, scissor );
		layer.m_drawn = { };
	}

	void D3d9RenderInterface::CompositeLayers( Rml::LayerHandle source, Rml::LayerHandle destination,
	                                           Rml::BlendMode                               blend_mode,
	                                           Rml::Span< const Rml::CompiledFilterHandle > filters ) {
		// a layer that couldn't be made was drawn into its destination already.
		if( !m_in_frame || source == 0 || source == destination )
			return;

		const float opacity = opacity_of( filters );
		set_target( destination );

		// blended, only what was drawn on the layer can change the target;
		// replacing, the rest of the layer is transparent and replaces too.
		const bool replace = blend_mode == Rml::BlendMode::Replace;
		RECT       area    = replace ? whole( ) : m_layers[ source - 1 ].m_drawn;

		if( m_scissor_enabled )
			area = intersect( area, m_scissor );

		if( opacity > 0.0f && !empty( area ) ) {
			draw_layer( source, area, opacity, replace );
			mark_drawn( destination, area );
		}

		// RmlUi keeps drawing to the top layer until it pops it.
		set_target( top_layer( ) );
	}

	void D3d9RenderInterface::draw_layer( Rml::LayerHandle layer, const RECT& area, float opacity, bool replace ) {
		if( replace )
			m_device->SetRenderState( D3DRS_ALPHABLENDENABLE, FALSE );

		m_device->SetScissorRect( &area );
		m_device->SetRenderState( D3DRS_SCISSORTESTENABLE, TRUE );

		// the layer's texels land on the target's pixels one to one.
		const auto alpha = static_cast< std::uint8_t >( std::lround( opacity * 255.0f ) );
		draw_texture_quad( m_layers[ layer - 1 ].m_texture.get( ), to_d3d_colour( alpha, alpha, alpha, alpha ) );

		restore_scissor( );

		if( replace )
			m_device->SetRenderState( D3DRS_ALPHABLENDENABLE, TRUE );
	}

	void D3d9RenderInterface::PopLayer( ) {
		if( m_depth == 0 )
			return;

		--m_depth;

		if( m_in_frame )
			set_target( top_layer( ) );
	}

	Rml::LayerHandle D3d9RenderInterface::top_layer( ) const noexcept {
		if( m_depth == 0 )
			return 0;

		return m_stack[ std::min( m_depth, max_layers ) - 1 ];
	}

	void D3d9RenderInterface::set_target( Rml::LayerHandle layer ) {
		m_device->SetRenderTarget( 0, layer == 0 ? m_back_buffer.get( ) : m_layers[ layer - 1 ].m_surface.get( ) );
		m_device->SetScissorRect( &m_scissor );
	}

	void D3d9RenderInterface::mark_drawn( Rml::LayerHandle layer, const RECT& area ) noexcept {
		const RECT clipped = intersect( area, whole( ) );
		if( layer == 0 || empty( clipped ) )
			return;

		RECT& drawn = m_layers[ layer - 1 ].m_drawn;
		if( empty( drawn ) ) {
			drawn = clipped;
			return;
		}

		// one rect around both.
		drawn.left   = std::min( drawn.left, clipped.left );
		drawn.top    = std::min( drawn.top, clipped.top );
		drawn.right  = std::max( drawn.right, clipped.right );
		drawn.bottom = std::max( drawn.bottom, clipped.bottom );
	}

	void D3d9RenderInterface::release_layers( ) noexcept {
		for( layer_t& layer : m_layers ) {
			layer.m_surface.reset( );
			layer.m_texture.reset( );
			layer.m_drawn = { };
		}
	}
}

#include "crosshair.h"

#include "render/ui_images.h"

#include <cstdint>
#include <vector>

// the crosshair's preview: the picture on its settings heading.

namespace p2sr::crosshair {
	namespace {
		// the two names the preview alternates between: the renderer keeps
		// a texture per source, so a changed picture gets the name not shown.
		constexpr const char* preview_names[]{ "crosshair_preview_a", "crosshair_preview_b" };
	}

	// the crosshair and an example quickhud, as they look with the options now;
	// built on a change, never per frame.
	void Crosshair::build_preview( ) {
		if( !m_sources.m_set_preview )
			return;

		std::vector< std::uint8_t > pixels( static_cast< std::size_t >( preview_side ) * preview_side * 4, 0 );
		preview_quickhud( pixels.data( ) );
		preview_crosshair( pixels.data( ) );

		// the name not shown: its old texture goes with it.
		const int   next = m_preview == 0 ? 1 : 0;
		const char* name = preview_names[ next ];
		remove_ui_image( name );

		// Point scaling draws it nearest pixel, like the game's own crosshair.
		const bool nearest = m_options.m_scaling == scaling_t::point;
		if( !add_ui_image( name, preview_side, preview_side, pixels.data( ), nearest ) )
			return;

		char source[ 64 ]{ };
		if( !ui_image_source( name, source, sizeof( source ) ) )
			return;

		m_sources.m_set_preview( m_sources.m_context, source );
		m_preview = next;
	}

	void Crosshair::preview_quickhud( std::uint8_t* pixels ) const {
		// blue placed, orange not.
		quickhud_state_t example{ };
		example.m_held          = true;
		example.m_can_fire[ 0 ] = true;
		example.m_can_fire[ 1 ] = true;
		example.m_placed[ 0 ]   = true;

		// a hidden portal indicator: no pictures, and quickhud_rects gives no shapes.
		if( m_quickhud_options.m_hidden || !quickhud_pictures( ) ) {
			rect_list_t rects{ };
			quickhud_rects( m_quickhud_options, example, preview_scale, rects );
			rasterize( rects, preview_side, pixels );
			return;
		}

		for( int side = 0; side < 2; ++side ) {
			const picture_t&      picture = m_set[ side ][ example.m_placed[ side ] ? 1 : 0 ];
			const picture_place_t place   = side_place( side, picture.m_width, picture.m_height, preview_scale );
			draw_picture( { picture.m_pixels.data( ), picture.m_width, picture.m_height }, place, preview_side, pixels );
		}
	}

	void Crosshair::preview_crosshair( std::uint8_t* pixels ) const {
		if( !crosshair_picture( ) ) {
			rect_list_t rects{ };
			crosshair_rects( m_options, preview_scale, rects );
			rasterize( rects, preview_side, pixels );
			return;
		}

		picture_layer_t   layers[ max_picture_layers ];
		const std::size_t layer_count = crosshair_picture_layers( m_picture.m_width, m_picture.m_height, m_options,
		                                                          preview_scale, layers );

		for( std::size_t index = 0; index < layer_count; ++index )
			draw_picture( { m_picture.m_pixels.data( ), m_picture.m_width, m_picture.m_height }, layers[ index ].m_place,
			              preview_side, pixels, layers[ index ].m_tint );
	}

	void Crosshair::remove_preview( ) {
		// the heading lets go of the picture before it goes.
		if( m_preview >= 0 && m_sources.m_set_preview )
			m_sources.m_set_preview( m_sources.m_context, "" );

		for( const char* name : preview_names )
			remove_ui_image( name );

		m_preview = -1;
	}
}

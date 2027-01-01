#include "crosshair.h"

#include "crosshair_styles.h"

#include "render/ui_images.h"

#include <algorithm>
#include <cstdint>
#include <vector>

// the crosshair's preview: the picture on its settings heading.

namespace p2sr::crosshair {
	namespace {
		// the two names the preview alternates between: the renderer keeps
		// a texture per source, so a changed picture gets the name not shown.
		constexpr const char* preview_names[]{ "crosshair_preview_a", "crosshair_preview_b" };
	}

	// the game's portal indicator is wider than what else the preview shows, and grows with the crosshair's size.
	float Crosshair::stock_indicator_size( ) const {
		const bool sized = crosshair_has_width( *m_sources.m_config ) && m_options.m_pixels > 0.0f;
		return sized ? m_options.m_pixels / stock_crosshair_pixels : 1.0f;
	}

	float Crosshair::fitting_scale( ) const {
		if( m_own_quickhud || !indicator_shown( *m_sources.m_config ) )
			return preview_scale;

		// 10 pixels from the edge, clear of the walls' names.
		const float fits = static_cast< float >( preview_side / 2 - 10 ) / stock_indicator_reach;
		return std::min( preview_scale, fits / stock_indicator_size( ) );
	}

	// the crosshair and an example quickhud, as they look with the options now, or
	// nothing for one that is off; built on a change, never per frame.
	void Crosshair::build_preview( ) {
		if( !m_sources.m_set_preview )
			return;

		std::vector< std::uint8_t > pixels( static_cast< std::size_t >( preview_side ) * preview_side * 4, 0 );
		const float                 scale = fitting_scale( );
		preview_quickhud( scale, pixels.data( ) );
		preview_crosshair( scale, pixels.data( ) );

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

	void Crosshair::preview_quickhud( float scale, std::uint8_t* pixels ) const {
		if( !indicator_shown( *m_sources.m_config ) )
			return;

		if( !m_own_quickhud ) {
			rasterize_stock_indicator( scale * stock_indicator_size( ), preview_side, pixels );
			return;
		}

		// blue placed, orange not.
		quickhud_state_t example{ };
		example.m_held          = true;
		example.m_can_fire[ 0 ] = true;
		example.m_can_fire[ 1 ] = true;
		example.m_placed[ 0 ]   = true;

		if( !quickhud_pictures( ) ) {
			rect_list_t rects{ };
			quickhud_rects( m_quickhud_options, example, scale, rects );
			rasterize( rects, preview_side, pixels );
			return;
		}

		for( int side = 0; side < 2; ++side ) {
			const picture_t&      picture = m_set[ side ][ example.m_placed[ side ] ? 1 : 0 ];
			const picture_place_t place   = side_place( side, picture.m_width, picture.m_height, scale );
			draw_picture( { picture.m_pixels.data( ), picture.m_width, picture.m_height }, place, preview_side, pixels );
		}
	}

	void Crosshair::preview_crosshair( float scale, std::uint8_t* pixels ) const {
		if( !crosshair_shown( *m_sources.m_config ) )
			return;

		if( !m_own_crosshair ) {
			rect_list_t rects{ };
			stock_crosshair_rects( m_options.m_pixels, scale, rects );
			rasterize( rects, preview_side, pixels );
			return;
		}

		if( !crosshair_picture( ) ) {
			rect_list_t rects{ };
			crosshair_rects( m_options, scale, rects );
			rasterize( rects, preview_side, pixels );
			return;
		}

		picture_layer_t   layers[ max_picture_layers ];
		const std::size_t layer_count = crosshair_picture_layers( m_picture.m_width, m_picture.m_height, m_options,
		                                                          scale, layers );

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

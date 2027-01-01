#include "crosshair.h"

#include "crosshair_styles.h"

#include "render/ui_images.h"

#include <cstdint>
#include <vector>

// the crosshair's preview in Settings: the crosshair and the portal indicator as large as the game draws them.
namespace p2sr::crosshair {
	namespace {
		// the two names the preview alternates between: the renderer keeps
		// a texture per source, so a changed picture gets the name not shown.
		constexpr const char* preview_names[]{ "crosshair_preview_a", "crosshair_preview_b" };

		// its picture, a screen pixel for each of its own (crosshair_preview.rcss): a larger crosshair is cut at its edge.
		constexpr std::int32_t preview_side{ max_ui_image_side };
	}

	// how large the game draws its own, 1 at its stock size (CrosshairScale): the size row's 0 leaves it alone.
	float Crosshair::stock_scale( ) const {
		if( !crosshair_has_width( *m_sources.m_config ) )
			return m_scale;

		return m_options.m_pixels > 0.0f ? m_scale * m_options.m_pixels / stock_crosshair_pixels : 1.0f;
	}

	// the crosshair and an example quickhud, as they look with the options now, or
	// nothing for one that is off; built on a change, never per frame.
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

		if( !add_ui_image( name, preview_side, preview_side, pixels.data( ) ) )
			return;

		char source[ 64 ]{ };
		if( !ui_image_source( name, source, sizeof( source ) ) )
			return;

		m_sources.m_set_preview( m_sources.m_context, source );
		m_preview = next;
	}

	void Crosshair::preview_quickhud( std::uint8_t* pixels ) const {
		if( !indicator_shown( *m_sources.m_config ) )
			return;

		if( !m_own_quickhud ) {
			rasterize_stock_indicator( stock_scale( ), preview_side, pixels );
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
			quickhud_rects( m_quickhud_options, example, m_scale, rects );
			rasterize( rects, preview_side, pixels );
			return;
		}

		for( int side = 0; side < 2; ++side ) {
			const picture_t&      picture = m_set[ side ][ example.m_placed[ side ] ? 1 : 0 ];
			const picture_place_t place   = side_place( side, picture.m_width, picture.m_height, m_scale );
			const image_t         drawn   = preview_picture( picture, place );
			draw_picture( { drawn.m_pixels.data( ), drawn.m_width, drawn.m_height }, place, preview_side, pixels );
		}
	}

	void Crosshair::preview_crosshair( std::uint8_t* pixels ) const {
		if( !crosshair_shown( *m_sources.m_config ) )
			return;

		if( !m_own_crosshair ) {
			rect_list_t rects{ };
			stock_crosshair_rects( stock_scale( ), rects );
			rasterize( rects, preview_side, pixels );
			return;
		}

		if( !crosshair_picture( ) ) {
			rect_list_t rects{ };
			crosshair_rects( m_options, m_scale, rects );
			rasterize( rects, preview_side, pixels );
			return;
		}

		picture_layer_t   layers[ max_picture_layers ];
		const std::size_t layer_count = crosshair_picture_layers( m_picture.m_width, m_picture.m_height, m_options,
		                                                          m_scale, layers );

		// the outline's copies are as large as the picture itself.
		const image_t drawn = preview_picture( m_picture, layers[ 0 ].m_place );
		for( std::size_t index = 0; index < layer_count; ++index )
			draw_picture( { drawn.m_pixels.data( ), drawn.m_width, drawn.m_height }, layers[ index ].m_place, preview_side,
			              pixels, layers[ index ].m_tint );
	}

	// a picture for the preview: with Smooth at the size it has there, with Point its own pixels, which are drawn larger.
	image_t Crosshair::preview_picture( const picture_t& picture, const picture_place_t& place ) const {
		if( m_options.m_scaling == scaling_t::point )
			return { picture.m_width, picture.m_height, picture.m_pixels };

		return filtered_picture( { picture.m_pixels.data( ), picture.m_width, picture.m_height }, place.m_width,
		                         place.m_height );
	}

	void Crosshair::remove_preview( ) {
		// Settings lets go of the picture before it goes.
		if( m_preview >= 0 && m_sources.m_set_preview )
			m_sources.m_set_preview( m_sources.m_context, "" );

		for( const char* name : preview_names )
			remove_ui_image( name );

		m_preview = -1;
	}
}

#include "crosshair.h"

#include "crosshair_styles.h"

#include "render/ui_images.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <utility>
#include <vector>

// the crosshair's preview in Settings: the crosshair and the portal indicator as large as the game draws them.
namespace p2sr::crosshair {
	namespace {
		// the two names the preview alternates between: the renderer keeps
		// a texture per source, so a changed picture gets the name not shown.
		constexpr const char* preview_names[]{ "crosshair_preview_a", "crosshair_preview_b" };

		// its picture is only as large as what it shows, and at most this: more than the largest of the places it is shown over
		// has on a 3840x2160 screen (crosshair_preview.rcss).
		constexpr std::int32_t max_preview_side{ 1120 };

		// how far something goes from the centre, whichever way is the furthest.
		float reach_of( const rect_t& rect ) noexcept {
			return std::max( { -rect.m_x, -rect.m_y, rect.m_x + rect.m_width, rect.m_y + rect.m_height } );
		}

		float reach_of( const picture_place_t& place ) noexcept {
			return static_cast< float >(
			    std::max( { -place.m_left, -place.m_top, place.m_left + place.m_width, place.m_top + place.m_height } ) );
		}
	}

	// one of the two in the preview: the game's own portal indicator at a scale, shapes, or pictures.
	struct Crosshair::preview_part_t {
		struct picture_part_t {
			image_t                        m_image;
			std::vector< picture_layer_t > m_layers;
		};

		float                         m_stock_indicator{ };  // 0: not that one
		rect_list_t                   m_rects{ };
		std::vector< picture_part_t > m_pictures;

		float reach( ) const noexcept;
		void  draw( image_t& image ) const noexcept;
	};

	float Crosshair::preview_part_t::reach( ) const noexcept {
		float reach = stock_indicator_reach * m_stock_indicator;

		for( std::size_t index = 0; index < m_rects.m_count; ++index )
			reach = std::max( reach, reach_of( m_rects.m_rects[ index ] ) );

		for( const picture_part_t& picture : m_pictures ) {
			for( const picture_layer_t& layer : picture.m_layers )
				reach = std::max( reach, reach_of( layer.m_place ) );
		}

		return reach;
	}

	void Crosshair::preview_part_t::draw( image_t& image ) const noexcept {
		const std::int32_t  side   = image.m_width;
		std::uint8_t* const pixels = image.m_pixels.data( );

		rasterize_stock_indicator( m_stock_indicator, side, pixels );
		rasterize( m_rects, side, pixels );

		for( const picture_part_t& picture : m_pictures ) {
			const picture_pixels_t source{ picture.m_image.m_pixels.data( ), picture.m_image.m_width, picture.m_image.m_height };

			for( const picture_layer_t& layer : picture.m_layers )
				draw_picture( source, layer.m_place, side, pixels, layer.m_tint );
		}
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

		const preview_part_t quickhud  = preview_quickhud( );
		const preview_part_t crosshair = preview_crosshair( );

		// as large as they are: a slider that is dragged draws it again on every step.
		const auto         reach = static_cast< std::int32_t >( std::ceil( std::max( quickhud.reach( ), crosshair.reach( ) ) ) );
		const std::int32_t side  = 2 * std::clamp( reach, 1, max_preview_side / 2 );

		image_t image{ side, side, std::vector< std::uint8_t >( pixel_offset( 0, side, side ), 0 ) };
		quickhud.draw( image );
		crosshair.draw( image );
		premultiply_alpha( image.m_pixels.data( ), static_cast< std::size_t >( side ) * side );

		// the name not shown: its old texture goes with it.
		const int   next = m_preview == 0 ? 1 : 0;
		const char* name = preview_names[ next ];
		remove_ui_image( name );

		if( !add_ui_image( name, std::move( image ) ) )
			return;

		char source[ 64 ]{ };
		if( !ui_image_source( name, source, sizeof( source ) ) )
			return;

		m_sources.m_set_preview( m_sources.m_context, source, side );
		m_preview = next;
	}

	Crosshair::preview_part_t Crosshair::preview_quickhud( ) const {
		preview_part_t part;
		if( !indicator_shown( *m_sources.m_config ) )
			return part;

		if( !m_own_quickhud ) {
			part.m_stock_indicator = stock_scale( );
			return part;
		}

		// blue placed, orange not.
		quickhud_state_t example{ };
		example.m_held          = true;
		example.m_can_fire[ 0 ] = true;
		example.m_can_fire[ 1 ] = true;
		example.m_placed[ 0 ]   = true;

		if( !quickhud_pictures( ) ) {
			quickhud_rects( m_quickhud_options, example, m_scale, part.m_rects );
			return part;
		}

		for( int side = 0; side < 2; ++side ) {
			const picture_t&      picture = m_set[ side ][ example.m_placed[ side ] ? 1 : 0 ];
			const picture_place_t place   = side_place( side, picture.m_width, picture.m_height, m_scale );
			part.m_pictures.push_back( { preview_picture( picture, place ), { { place, 0xFFFFFFFFu } } } );
		}

		return part;
	}

	Crosshair::preview_part_t Crosshair::preview_crosshair( ) const {
		preview_part_t part;
		if( !crosshair_shown( *m_sources.m_config ) )
			return part;

		if( !m_own_crosshair ) {
			stock_crosshair_rects( stock_scale( ), part.m_rects );
			return part;
		}

		if( !crosshair_picture( ) ) {
			crosshair_rects( m_options, m_scale, part.m_rects );
			return part;
		}

		picture_layer_t   layers[ max_picture_layers ];
		const std::size_t layer_count = crosshair_picture_layers( m_picture.m_width, m_picture.m_height, m_options,
		                                                          m_scale, layers );

		// the outline's copies are as large as the picture itself.
		part.m_pictures.push_back( { preview_picture( m_picture, layers[ 0 ].m_place ), { layers, layers + layer_count } } );
		return part;
	}

	// a picture for the preview: with Smooth at the size it has there, with Point its own pixels, which are drawn larger.
	image_t Crosshair::preview_picture( const picture_t& picture, const picture_place_t& place ) const {
		const bool own_size = place.m_width == picture.m_width && place.m_height == picture.m_height;
		if( own_size || m_options.m_scaling == scaling_t::point )
			return { picture.m_width, picture.m_height, picture.m_pixels };

		return filtered_picture( { picture.m_pixels.data( ), picture.m_width, picture.m_height }, place.m_width,
		                         place.m_height );
	}

	void Crosshair::remove_preview( ) {
		// Settings lets go of the picture before it goes.
		if( m_preview >= 0 && m_sources.m_set_preview )
			m_sources.m_set_preview( m_sources.m_context, "", 0 );

		for( const char* name : preview_names )
			remove_ui_image( name );

		m_preview = -1;
	}
}

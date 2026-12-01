#include "hud_layout.h"

#include <cmath>
#include <cstring>

namespace p2sr::hud {
	namespace {
		// in anchor_t's order: row by row, three to a row.
		constexpr setting_choice_t anchors[]{
		    { "top_left", "Top left" },
		    { "top", "Top" },
		    { "top_right", "Top right" },
		    { "left", "Left" },
		    { "center", "Centre" },
		    { "right", "Right" },
		    { "bottom_left", "Bottom left" },
		    { "bottom", "Bottom" },
		    { "bottom_right", "Bottom right" },
		};
		static_assert( sizeof( anchors ) / sizeof( anchors[ 0 ] ) == anchor_count, "one choice per anchor" );

		const setting_choice_t* info( anchor_t anchor ) noexcept {
			const auto index = static_cast< std::size_t >( anchor );
			return index < anchor_count ? &anchors[ index ] : nullptr;
		}

		// a guide line closer than this to a box line counts as lined up.
		constexpr float aligned{ 0.5f };

		// one axis of the snap: the box's start, length and the screen's length.
		struct axis_t {
			float m_start;
			float m_length;
			float m_screen;
			bool  m_vertical;  // lines across x (vertical guides)
		};

		// calls visit( position, source ) for every target line on the axis.
		template < typename visit_t >
		void for_each_target( const axis_t& axis, const box_t* others, std::size_t other_count, float margin, visit_t&& visit ) {
			visit( 0.0f, guide_source_t::screen_edge );
			visit( axis.m_screen, guide_source_t::screen_edge );
			visit( axis.m_screen * 0.5f, guide_source_t::screen_center );
			if( margin > 0.0f ) {
				visit( margin, guide_source_t::safe_margin );
				visit( axis.m_screen - margin, guide_source_t::safe_margin );
			}
			for( std::size_t index = 0; others && index < other_count; ++index ) {
				const box_t& other  = others[ index ];
				const float  start  = axis.m_vertical ? other.m_x : other.m_y;
				const float  length = axis.m_vertical ? other.m_width : other.m_height;
				if( length <= 0.0f )
					continue;

				visit( start, guide_source_t::element );
				visit( start + length * 0.5f, guide_source_t::element );
				visit( start + length, guide_source_t::element );
			}
		}

		// the box's start moved so its nearest line within distance sits on a target.
		float snap_axis( const axis_t& axis, const box_t* others, std::size_t other_count, float margin, float distance ) {
			const float lines[]{ axis.m_start, axis.m_start + axis.m_length * 0.5f, axis.m_start + axis.m_length };
			float       best = distance;
			float       shift{ };
			bool        found{ };
			for_each_target( axis, others, other_count, margin, [ & ]( float target, guide_source_t ) {
				for( const float line : lines ) {
					const float gap = std::fabs( target - line );
					if( gap <= best ) {
						best  = gap;
						shift = target - line;
						found = true;
					}
				}
			} );

			return found ? axis.m_start + shift : axis.m_start;
		}

		// every target line the box lines up with on this axis, once each.
		void add_guides( const axis_t& axis, const box_t* others, std::size_t other_count, float margin, snap_t& snap ) {
			const float lines[]{ axis.m_start, axis.m_start + axis.m_length * 0.5f, axis.m_start + axis.m_length };
			for_each_target( axis, others, other_count, margin, [ & ]( float target, guide_source_t source ) {
				bool lined_up{ };
				for( const float line : lines )
					lined_up = lined_up || std::fabs( target - line ) <= aligned;
				if( !lined_up || snap.m_guide_count >= max_guides )
					return;

				for( std::size_t index = 0; index < snap.m_guide_count; ++index ) {
					const guide_t& guide = snap.m_guides[ index ];
					if( guide.m_vertical == axis.m_vertical && std::fabs( guide.m_position - target ) <= aligned )
						return;
				}
				snap.m_guides[ snap.m_guide_count++ ] = { axis.m_vertical, target, source };
			} );
		}

		// third of the screen a centre point is in: 0, 1 or 2.
		int third( float centre, float screen ) noexcept {
			if( screen <= 0.0f || centre < screen / 3.0f )
				return 0;

			return centre < screen * 2.0f / 3.0f ? 1 : 2;
		}

		float clamp_axis( float start, float length, float screen ) noexcept {
			if( start + length > screen )
				start = screen - length;

			return start < 0.0f ? 0.0f : start;
		}
	}

	float anchor_x( anchor_t anchor ) noexcept {
		return info( anchor ) ? static_cast< float >( static_cast< std::size_t >( anchor ) % 3 ) * 0.5f : 0.0f;
	}

	float anchor_y( anchor_t anchor ) noexcept {
		return info( anchor ) ? static_cast< float >( static_cast< std::size_t >( anchor ) / 3 ) * 0.5f : 0.0f;
	}

	const char* anchor_name( anchor_t anchor ) noexcept {
		const setting_choice_t* found = info( anchor );
		return found ? found->m_id : nullptr;
	}

	const char* anchor_label( anchor_t anchor ) noexcept {
		const setting_choice_t* found = info( anchor );
		return found ? found->m_label : nullptr;
	}

	const setting_choice_t* anchor_choices( ) noexcept {
		return anchors;
	}

	bool placement_setting( const char* name ) noexcept {
		constexpr const char* prefix = "hud_";
		constexpr std::size_t prefix_length{ 4 };
		constexpr const char* suffixes[]{ "_anchor", "_x", "_y" };
		if( !name || std::strncmp( name, prefix, prefix_length ) != 0 )
			return false;

		const std::size_t length = std::strlen( name );
		for( const char* suffix : suffixes ) {
			const std::size_t suffix_length = std::strlen( suffix );
			if( length > prefix_length + suffix_length && std::strcmp( name + length - suffix_length, suffix ) == 0 )
				return true;
		}

		return false;
	}

	bool anchor_named( const char* name, anchor_t& anchor ) noexcept {
		if( !name )
			return false;

		for( std::size_t index = 0; index < anchor_count; ++index ) {
			if( std::strcmp( anchors[ index ].m_id, name ) == 0 ) {
				anchor = static_cast< anchor_t >( index );
				return true;
			}
		}

		return false;
	}

	box_t layout_box( const layout_t& layout, float width, float height, float screen_width, float screen_height ) noexcept {
		const float x = anchor_x( layout.m_anchor );
		const float y = anchor_y( layout.m_anchor );
		return { ( x + layout.m_x ) * screen_width - x * width, ( y + layout.m_y ) * screen_height - y * height, width, height };
	}

	layout_t box_layout( const box_t& box, anchor_t anchor, float screen_width, float screen_height ) noexcept {
		if( !info( anchor ) )
			anchor = anchor_t::top_left;
		if( screen_width <= 0.0f || screen_height <= 0.0f )
			return { anchor, 0.0f, 0.0f };

		const float x = anchor_x( anchor );
		const float y = anchor_y( anchor );

		return { anchor, ( box.m_x + x * box.m_width ) / screen_width - x, ( box.m_y + y * box.m_height ) / screen_height - y };
	}

	anchor_t nearest_anchor( const box_t& box, float screen_width, float screen_height ) noexcept {
		const int column = third( box.m_x + box.m_width * 0.5f, screen_width );
		const int row    = third( box.m_y + box.m_height * 0.5f, screen_height );

		return static_cast< anchor_t >( row * 3 + column );
	}

	box_t clamp_box( const box_t& box, float screen_width, float screen_height ) noexcept {
		return { clamp_axis( box.m_x, box.m_width, screen_width ), clamp_axis( box.m_y, box.m_height, screen_height ), box.m_width, box.m_height };
	}

	std::int32_t hit_box( const box_t* boxes, std::size_t count, float x, float y ) noexcept {
		for( std::size_t index = count; boxes && index > 0; --index ) {
			const box_t& box = boxes[ index - 1 ];
			if( box.m_width > 0.0f && box.m_height > 0.0f && x >= box.m_x && x < box.m_x + box.m_width && y >= box.m_y && y < box.m_y + box.m_height )
				return static_cast< std::int32_t >( index - 1 );
		}

		return -1;
	}

	snap_t snap_box( const box_t& box, const box_t* others, std::size_t other_count, float screen_width, float screen_height, float margin, float distance ) noexcept {
		snap_t snap{ box };
		if( distance > 0.0f ) {
			snap.m_box.m_x = snap_axis( { box.m_x, box.m_width, screen_width, true }, others, other_count, margin, distance );
			snap.m_box.m_y = snap_axis( { box.m_y, box.m_height, screen_height, false }, others, other_count, margin, distance );
		}
		snap.m_box = clamp_box( snap.m_box, screen_width, screen_height );

		// the guides show what the final box lines up with, clamping included.
		if( distance > 0.0f ) {
			add_guides( { snap.m_box.m_x, snap.m_box.m_width, screen_width, true }, others, other_count, margin, snap );
			add_guides( { snap.m_box.m_y, snap.m_box.m_height, screen_height, false }, others, other_count, margin, snap );
		}

		return snap;
	}
}

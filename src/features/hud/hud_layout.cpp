#include "hud_layout.h"

#include "text.h"

#include <algorithm>
#include <array>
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

		// in layout_id_t's order.
		constexpr setting_choice_t layouts[]{
		    { "cm", "Challenge mode" },
		    { "fullgame", "Full game" },
		    { "practice", "Practice" },
		};
		static_assert( sizeof( layouts ) / sizeof( layouts[ 0 ] ) == layout_count, "one name per layout" );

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

		// a box's sides across the screen, and down it.
		axis_t across( const box_t& box, float screen_width ) noexcept {
			return { box.m_x, box.m_width, screen_width, true };
		}

		axis_t down( const box_t& box, float screen_height ) noexcept {
			return { box.m_y, box.m_height, screen_height, false };
		}

		// calls visit( position, source ) for every target line on the axis.
		template < typename visit_t >
		void for_each_target( const axis_t& axis, const box_t* others, std::size_t other_count, float margin,
		                      visit_t&& visit ) {
			// the screen itself.
			visit( 0.0f, guide_source_t::screen_edge );
			visit( axis.m_screen, guide_source_t::screen_edge );
			visit( axis.m_screen * 0.5f, guide_source_t::screen_center );

			// the safe margin inside its edges.
			if( margin > 0.0f ) {
				visit( margin, guide_source_t::safe_margin );
				visit( axis.m_screen - margin, guide_source_t::safe_margin );
			}

			// the other boxes: both edges and the middle.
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

		// the box's own lines on the axis: both edges and the middle.
		std::array< float, 3 > lines_of( const axis_t& axis ) noexcept {
			return { axis.m_start, axis.m_start + axis.m_length * 0.5f, axis.m_start + axis.m_length };
		}

		// the closest target so far, and the value it gives; of equals the last.
		struct closest_t {
			float m_gap;
			float m_value;

			void offer( float gap, float value ) noexcept {
				if( gap <= m_gap ) {
					m_gap   = gap;
					m_value = value;
				}
			}
		};

		void offer_shifts( closest_t& closest, const axis_t& axis, float target ) noexcept {
			for( const float line : lines_of( axis ) )
				closest.offer( std::fabs( target - line ), target - line );
		}

		// the box's start moved so its nearest line within distance sits on a target.
		float snap_axis( const axis_t& axis, const box_t* others, std::size_t other_count, float margin,
		                 float distance ) {
			closest_t shift{ distance, 0.0f };

			for_each_target( axis, others, other_count, margin,
			                 [ & ]( float target, guide_source_t ) { offer_shifts( shift, axis, target ); } );

			return axis.m_start + shift.m_value;
		}

		void add_guide( snap_t& snap, const axis_t& axis, float target, guide_source_t source ) noexcept {
			// does one of the box's lines sit on it?
			bool lined_up{ };

			for( const float line : lines_of( axis ) )
				lined_up = lined_up || std::fabs( target - line ) <= aligned;

			if( !lined_up || snap.m_guide_count >= max_guides )
				return;

			// the same place is shown once, whatever lines up there.
			for( std::size_t index = 0; index < snap.m_guide_count; ++index ) {
				const guide_t& guide = snap.m_guides[ index ];
				if( guide.m_vertical == axis.m_vertical && std::fabs( guide.m_position - target ) <= aligned )
					return;
			}

			snap.m_guides[ snap.m_guide_count++ ] = { axis.m_vertical, target, source };
		}

		// every target line the box lines up with on this axis, once each.
		void add_guides( const axis_t& axis, const box_t* others, std::size_t other_count, float margin,
		                 snap_t& snap ) {
			for_each_target( axis, others, other_count, margin, [ & ]( float target, guide_source_t source ) {
				add_guide( snap, axis, target, source );
			} );
		}

		// the scale that puts the box's moving edge on the target; length is the box's at scale 1.
		void offer_scale( closest_t& closest, const axis_t& axis, float length, float target ) noexcept {
			const float edge = axis.m_start + axis.m_length;

			if( target > axis.m_start )
				closest.offer( std::fabs( target - edge ), ( target - axis.m_start ) / length );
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

	float screen_x( const layout_t& layout ) noexcept {
		return std::clamp( anchor_x( layout.m_anchor ) + layout.m_x, 0.0f, 1.0f );
	}

	float screen_y( const layout_t& layout ) noexcept {
		return std::clamp( anchor_y( layout.m_anchor ) + layout.m_y, 0.0f, 1.0f );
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

	const char* layout_name( layout_id_t layout ) noexcept {
		const auto index = static_cast< std::size_t >( layout );
		return index < layout_count ? layouts[ index ].m_id : nullptr;
	}

	const char* layout_label( layout_id_t layout ) noexcept {
		const auto index = static_cast< std::size_t >( layout );
		return index < layout_count ? layouts[ index ].m_label : nullptr;
	}

	bool layout_named( const char* name, layout_id_t& layout ) noexcept {
		for( std::size_t index = 0; name && index < layout_count; ++index ) {
			if( std::strcmp( layouts[ index ].m_id, name ) == 0 ) {
				layout = static_cast< layout_id_t >( index );
				return true;
			}
		}

		return false;
	}

	layout_id_t choose_layout( run_mode_t mode, bool challenge_mode ) noexcept {
		if( mode == run_mode_t::practice )
			return layout_id_t::practice;

		return challenge_mode ? layout_id_t::challenge_mode : layout_id_t::fullgame;
	}

	bool same_placement( const placement_t& a, const placement_t& b ) noexcept {
		if( a.m_visible != b.m_visible || a.m_layout.m_anchor != b.m_layout.m_anchor )
			return false;

		return std::fabs( a.m_layout.m_x - b.m_layout.m_x ) < 1e-4f &&
		       std::fabs( a.m_layout.m_y - b.m_layout.m_y ) < 1e-4f;
	}

	std::string format_placement( const placement_t& placement ) {
		const layout_t& place  = placement.m_layout;
		const char*     anchor = anchor_name( place.m_anchor );

		std::string text = placement.m_visible ? "1 " : "0 ";
		text += anchor ? anchor : "top_left";
		text += " " + format_decimal( place.m_x ) + " " + format_decimal( place.m_y );

		return text;
	}

	bool parse_placement( const char* text, placement_t& placement ) {
		if( !text )
			return false;

		// four words: the switch, the anchor and the two offsets.
		std::string words[ 4 ];
		std::size_t count{ };

		for( const char* character = text; *character; ++character ) {
			if( *character == ' ' ) {
				if( !words[ count ].empty( ) && ++count == 4 )
					return false;

				continue;
			}

			words[ count ] += *character;
		}

		// exactly four, and the switch is 0 or 1.
		if( count != 3 || words[ 3 ].empty( ) )
			return false;

		if( words[ 0 ] != "0" && words[ 0 ] != "1" )
			return false;

		// the anchor by name, the offsets no larger than the screen.
		placement_t parsed{ };
		double      x{ }, y{ };

		if( !anchor_named( words[ 1 ].c_str( ), parsed.m_layout.m_anchor ) )
			return false;

		if( !parse_decimal( words[ 2 ], x ) || !parse_decimal( words[ 3 ], y ) )
			return false;

		if( std::fabs( x ) > 1.0 || std::fabs( y ) > 1.0 )
			return false;

		parsed.m_visible    = words[ 0 ] == "1";
		parsed.m_layout.m_x = static_cast< float >( x );
		parsed.m_layout.m_y = static_cast< float >( y );
		placement           = parsed;

		return true;
	}

	box_t layout_box( const layout_t& layout, float width, float height, float screen_width,
	                  float screen_height ) noexcept {
		const float x = anchor_x( layout.m_anchor );
		const float y = anchor_y( layout.m_anchor );

		return { ( x + layout.m_x ) * screen_width - x * width, ( y + layout.m_y ) * screen_height - y * height, width,
		         height };
	}

	layout_t box_layout( const box_t& box, anchor_t anchor, float screen_width, float screen_height ) noexcept {
		if( !info( anchor ) )
			anchor = anchor_t::top_left;

		if( screen_width <= 0.0f || screen_height <= 0.0f )
			return { anchor, 0.0f, 0.0f };

		const float x = anchor_x( anchor );
		const float y = anchor_y( anchor );

		return { anchor, ( box.m_x + x * box.m_width ) / screen_width - x,
		         ( box.m_y + y * box.m_height ) / screen_height - y };
	}

	anchor_t nearest_anchor( const box_t& box, float screen_width, float screen_height ) noexcept {
		const int column = third( box.m_x + box.m_width * 0.5f, screen_width );
		const int row    = third( box.m_y + box.m_height * 0.5f, screen_height );

		return static_cast< anchor_t >( row * 3 + column );
	}

	box_t clamp_box( const box_t& box, float screen_width, float screen_height ) noexcept {
		return { clamp_axis( box.m_x, box.m_width, screen_width ), clamp_axis( box.m_y, box.m_height, screen_height ),
		         box.m_width, box.m_height };
	}

	std::int32_t hit_box( const box_t* boxes, std::size_t count, float x, float y ) noexcept {
		for( std::size_t index = count; boxes && index > 0; --index ) {
			const box_t& box = boxes[ index - 1 ];
			if( box.m_width <= 0.0f || box.m_height <= 0.0f )
				continue;

			const bool inside_x = x >= box.m_x && x < box.m_x + box.m_width;
			const bool inside_y = y >= box.m_y && y < box.m_y + box.m_height;

			if( inside_x && inside_y )
				return static_cast< std::int32_t >( index - 1 );
		}

		return -1;
	}

	snap_t snap_box( const box_t& box, const box_t* others, std::size_t other_count, float screen_width,
	                 float screen_height, float margin, float distance ) noexcept {
		snap_t snap{ box };

		// each axis by itself, then back inside the screen.
		if( distance > 0.0f ) {
			snap.m_box.m_x = snap_axis( across( box, screen_width ), others, other_count, margin, distance );
			snap.m_box.m_y = snap_axis( down( box, screen_height ), others, other_count, margin, distance );
		}

		snap.m_box = clamp_box( snap.m_box, screen_width, screen_height );

		// the guides show what the final box lines up with, clamping included.
		if( distance > 0.0f ) {
			add_guides( across( snap.m_box, screen_width ), others, other_count, margin, snap );
			add_guides( down( snap.m_box, screen_height ), others, other_count, margin, snap );
		}

		return snap;
	}

	snap_t snap_resize( const box_t& box, float x, float y, float least, float most, const box_t* others,
	                    std::size_t other_count, float screen_width, float screen_height, float margin,
	                    float distance ) noexcept {
		snap_t snap{ box };

		if( !( box.m_width > 0.0f ) || !( box.m_height > 0.0f ) )
			return snap;

		// the edge farther past the pointer follows it.
		float scale = std::max( ( x - box.m_x ) / box.m_width, ( y - box.m_y ) / box.m_height );

		if( distance > 0.0f ) {
			const box_t scaled{ box.m_x, box.m_y, box.m_width * scale, box.m_height * scale };

			// the nearest target to either moving edge, on its own side of the corner kept.
			closest_t snapped{ distance, scale };

			for( const bool vertical : { true, false } ) {
				const axis_t axis   = vertical ? across( scaled, screen_width ) : down( scaled, screen_height );
				const float  length = vertical ? box.m_width : box.m_height;
				for_each_target( axis, others, other_count, margin, [ & ]( float target, guide_source_t ) {
					offer_scale( snapped, axis, length, target );
				} );
			}

			scale = snapped.m_value;
		}

		// within its range, and never past the screen's right or bottom edge. one that is past it already can stay so.
		const float room = std::min( ( screen_width - box.m_x ) / box.m_width,
		                             ( screen_height - box.m_y ) / box.m_height );
		scale            = std::max( least, std::min( { scale, most, std::max( room, 1.0f ) } ) );
		snap.m_box       = { box.m_x, box.m_y, box.m_width * scale, box.m_height * scale };

		if( distance > 0.0f ) {
			add_guides( across( snap.m_box, screen_width ), others, other_count, margin, snap );
			add_guides( down( snap.m_box, screen_height ), others, other_count, margin, snap );
		}

		return snap;
	}
}

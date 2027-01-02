#include "hud_editor.h"

#include "screen_input.h"
#include "ui_scale.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>

// the HUD editor's mouse and keys: elements dragged, resized and nudged into place.
// Setting the editor up and its frames are in hud_editor.cpp.
namespace p2sr::hud {
	namespace {
		// a modifier flag from the event's arguments ("1" or "0").
		bool flag( const char* const* arguments, std::size_t count, std::size_t index ) noexcept {
			std::int32_t value{ };
			return argument_number( arguments, count, value, index ) && value != 0;
		}

		// x and y, the event's first two arguments.
		bool point( const char* const* arguments, std::size_t count, float& x, float& y ) noexcept {
			std::int32_t left{ }, top{ };
			if( !argument_number( arguments, count, left ) || !argument_number( arguments, count, top, 1 ) )
				return false;

			x = static_cast< float >( left );
			y = static_cast< float >( top );

			return true;
		}
	}

	// -- the document's events --

	void HudEditor::on_press( const char* const* arguments, std::size_t count ) {
		float x{ }, y{ };
		if( point( arguments, count, x, y ) )
			press( x, y );
	}

	void HudEditor::on_move( const char* const* arguments, std::size_t count ) {
		float x{ }, y{ };
		if( point( arguments, count, x, y ) )
			move( x, y, flag( arguments, count, 2 ) );
	}

	void HudEditor::on_release( const char* const* arguments, std::size_t count ) {
		float x{ }, y{ };
		if( point( arguments, count, x, y ) )
			release( x, y, flag( arguments, count, 2 ) );
	}

	void HudEditor::on_key( const char* const* arguments, std::size_t count ) {
		std::int32_t pressed{ };
		if( argument_number( arguments, count, pressed ) )
			key( pressed, flag( arguments, count, 1 ), flag( arguments, count, 2 ) );
	}

	// -- the mouse --

	void HudEditor::press( float x, float y ) {
		// the Share panel is over the stage: the layout holds still under it.
		if( m_share.showing( ) )
			return;

		// still dragging: the mouse was let go outside the window, unheard. the drag ends here.
		release( x, y, false );

		boxes_t boxes{ };

		for( std::size_t at = 0; at < m_item_count; ++at )
			boxes[ at ] = item_box( at );

		// the selected element's resize handle, over everything.
		const std::int32_t selected = selected_slot( );
		const float        handle   = editor_handle_dp * ui_hud_dp_ratio( m_screen_height );
		m_press_x                   = x;
		m_press_y                   = y;
		m_pointer_x                 = x;
		m_pointer_y                 = y;
		m_free                      = false;

		if( selected >= 0 && editor_handle_hit( boxes[ static_cast< std::size_t >( selected ) ], x, y, handle ) ) {
			grab_handle( boxes[ static_cast< std::size_t >( selected ) ], x, y );
			return;
		}

		// else the topmost element there, or none.
		const std::int32_t hit = hit_box( boxes.data( ), m_item_count, x, y );
		select( hit >= 0 ? m_items[ static_cast< std::size_t >( hit ) ].m_index : -1 );

		if( hit < 0 )
			return;

		// the pointer keeps hold of it where it was pressed.
		const box_t& box = boxes[ static_cast< std::size_t >( hit ) ];
		m_dragging       = true;
		m_grab_x         = x - box.m_x;
		m_grab_y         = y - box.m_y;
		m_live           = registry( ).layout( static_cast< std::size_t >( m_selected ) );

		// a size still tweening ends: the dragged frame follows the pointer directly.
		refresh( );
	}

	// starts resizing the selected element, whose box this is.
	void HudEditor::grab_handle( const box_t& box, float x, float y ) {
		const auto index = static_cast< std::size_t >( m_selected );

		m_dragging    = true;
		m_resizing    = true;
		m_resize_from = box;
		m_resize_size = registry( ).values( index )[ option_size ];
		m_grab_x      = x - ( box.m_x + box.m_width );
		m_grab_y      = y - ( box.m_y + box.m_height );
		m_live        = registry( ).layout( index );

		describe( );
		publish( );
	}

	std::size_t HudEditor::other_boxes( std::size_t frame, boxes_t& others ) const noexcept {
		std::size_t count{ };

		for( std::size_t other = 0; other < m_item_count; ++other ) {
			const box_t box = item_box( other );
			if( other != frame && box.m_width > 0.0f )
				others[ count++ ] = box;
		}

		return count;
	}

	void HudEditor::show_guides( const snap_t& snap ) noexcept {
		m_guide_count = snap.m_guide_count;

		for( std::size_t guide = 0; guide < snap.m_guide_count; ++guide )
			m_guides[ guide ] = { snap.m_guides[ guide ].m_vertical, snap.m_guides[ guide ].m_position };
	}

	layout_t HudEditor::place_of( std::size_t index, const box_t& box ) const noexcept {
		// back where it is saved, was before the last change, or was when the editor opened?
		const layouts_t&   before = m_undo.empty( ) ? m_saved : m_undo.back( ).m_layouts;
		const std::string& id     = registry( ).element( index )->m_id;

		for( const layouts_t* layouts : { &m_now, &before, &m_saved } ) {
			const saved_t* element = find( *layouts, id );
			if( !element )
				continue;

			const placement_t& had  = element->m_places[ static_cast< std::size_t >( m_layout ) ];
			const layout_t     here = box_layout( box, had.m_layout.m_anchor, m_screen_width, m_screen_height );
			if( same_placement( { here, had.m_visible }, had ) )
				return had.m_layout;
		}

		const anchor_t anchor = nearest_anchor( box, m_screen_width, m_screen_height );
		return box_layout( box, anchor, m_screen_width, m_screen_height );
	}

	void HudEditor::move( float x, float y, bool free ) {
		if( !m_dragging || m_selected < 0 )
			return;

		m_pointer_x = x;
		m_pointer_y = y;
		m_free      = free;

		if( m_resizing ) {
			resize_move( x, y, free );
			return;
		}

		// where the pointer takes it.
		const auto  index = static_cast< std::size_t >( m_selected );
		const auto  frame = static_cast< std::size_t >( slot( index ) );
		const box_t held  = item_box( frame );
		const box_t moved{ x - m_grab_x, y - m_grab_y, held.m_width, held.m_height };

		// snapped to the screen and the other elements, unless Alt is held.
		boxes_t           others{ };
		const std::size_t other_count = other_boxes( frame, others );
		const float       margin      = free ? 0.0f : safe_margin_share * m_screen_height;
		const float       distance    = free ? 0.0f : snap_distance_share * m_screen_height;
		const snap_t      snap        = snap_box( moved, { others.data( ), other_count, m_screen_width, m_screen_height,
		                                                   margin, distance } );

		// shown there at once, saved on release.
		m_live = place_of( index, snap.m_box );
		registry( ).show( index, m_live, true );

		m_items[ frame ].m_left = snap.m_box.m_x;
		m_items[ frame ].m_top  = snap.m_box.m_y;

		show_guides( snap );
		describe( );
		publish( );
	}

	void HudEditor::release( float x, float y, bool free ) {
		if( !m_dragging || m_selected < 0 )
			return;

		// let go where it was pressed, nothing changes: nothing snaps, and nothing is saved.
		const bool moved = x != m_press_x || y != m_press_y;
		move( x, y, free || !moved );
		const auto  index = static_cast< std::size_t >( m_selected );
		const box_t box   = item_box( static_cast< std::size_t >( slot( index ) ) );

		// the size the handle left, saved with the place that keeps its corner.
		if( moved && m_resizing ) {
			const float        resized = m_resize_size * box.m_width / m_resize_from.m_width;
			const std::int32_t size    = nearest_value( *common_options( ), resized );

			if( registry( ).set_value( index, option_size, size ) )
				spread_option( index, option_size );
		}

		m_dragging    = false;
		m_resizing    = false;
		m_guide_count = 0;

		if( moved )
			commit( index, box, merge_t::none );
		else
			show_again( index );
	}

	void HudEditor::let_go( ) {
		release( m_pointer_x, m_pointer_y, m_free );
	}

	// the resize handle held at x, y: the frame and the element take the
	// size at once, its top-left corner kept; the size option is set on
	// release, so a drag saves once.
	void HudEditor::resize_move( float x, float y, bool free ) {
		const auto index = static_cast< std::size_t >( m_selected );
		const auto frame = static_cast< std::size_t >( slot( index ) );

		// how small and how large the size option lets it get.
		const option_t& size_option = *common_options( );
		const auto      size_before = static_cast< float >( m_resize_size );
		const float     least       = static_cast< float >( size_option.m_minimum ) / size_before;
		const float     most        = static_cast< float >( size_option.m_maximum ) / size_before;

		// snapped to the screen and the other elements, unless Alt is held.
		boxes_t           others{ };
		const std::size_t other_count = other_boxes( frame, others );
		const float       margin      = free ? 0.0f : safe_margin_share * m_screen_height;
		const float       distance    = free ? 0.0f : snap_distance_share * m_screen_height;
		const snap_t      snap        = snap_resize( m_resize_from, x - m_grab_x, y - m_grab_y, least, most,
		                                             { others.data( ), other_count, m_screen_width, m_screen_height,
		                                               margin, distance } );

		// on the option's whole percents.
		const float        resized = m_resize_size * snap.m_box.m_width / m_resize_from.m_width;
		const std::int32_t size    = nearest_value( size_option, resized );
		const float        scale   = static_cast< float >( size ) / size_before;
		const float        width   = m_resize_from.m_width * scale;
		const float        height  = m_resize_from.m_height * scale;
		const box_t        box{ m_resize_from.m_x, m_resize_from.m_y, width, height };

		// shown at once: the place that keeps the corner, and the scale.
		const option_values_t values = registry( ).values( index );
		const char*           id     = registry( ).element( index )->m_id.c_str( );
		m_live                       = place_of( index, box );
		registry( ).show( index, m_live, true );
		ui( ).set_hud_element_style( id, registry( ).scale( ) * static_cast< float >( size ) / 100.0f,
		                             opacity_of( values ), panel_of( values ) );

		// the frame with it, without a tween.
		const double now = get< Hud >( ).clock( );
		m_sizes[ frame ].m_width.settle( box.m_width, now );
		m_sizes[ frame ].m_height.settle( box.m_height, now );
		m_items[ frame ].m_left   = box.m_x;
		m_items[ frame ].m_top    = box.m_y;
		m_items[ frame ].m_width  = box.m_width;
		m_items[ frame ].m_height = box.m_height;

		show_guides( snap );
		describe( );
		publish( );
	}

	// saves the place of an element dropped or nudged to a box, kept on the screen.
	void HudEditor::commit( std::size_t index, const box_t& box, merge_t merge ) {
		const box_t kept = clamp_box( box, m_screen_width, m_screen_height );
		registry( ).set_layout( index, place_of( index, kept ) );
		spread_place( index );
		keep_undo( merge );
		show_again( index );
	}

	// a size option changed from scale_before. the frame tweens with the element's scale from now on, not
	// once the UI has measured it a few frames later. an element the new size would push off the screen
	// moves back, its anchor kept, before the UI draws it, so the scale never tweens through a place off it.
	void HudEditor::resize( std::size_t index, float scale_before ) {
		const float        scale = scale_of( registry( ).values( index ) );
		const std::int32_t at    = slot( index );
		if( scale == scale_before || scale_before <= 0.0f )
			return;

		if( at < 0 || item_box( static_cast< std::size_t >( at ) ).m_width <= 0.0f )
			return;

		// the frame grows or shrinks as much as the element.
		const double  now  = get< Hud >( ).clock( );
		const float   grow = scale / scale_before;
		frame_size_t& size = m_sizes[ static_cast< std::size_t >( at ) ];
		size.m_width.tween( size.m_width.m_to * grow, now );
		size.m_height.tween( size.m_height.m_to * grow, now );

		// does it still fit where it is?
		const layout_t place  = registry( ).layout( index );
		const box_t    box    = layout_box( place, size.m_width.m_to, size.m_height.m_to, m_screen_width, m_screen_height );
		const box_t    inside = clamp_box( box, m_screen_width, m_screen_height );
		if( inside.m_x == box.m_x && inside.m_y == box.m_y )
			return;

		registry( ).set_layout( index, box_layout( inside, place.m_anchor, m_screen_width, m_screen_height ) );
		show_element( index );
	}

	// -- the keys --

	void HudEditor::key( std::int32_t key, bool shift, bool control ) {
		// the Share panel's name field takes the keys; Escape closes it.
		if( m_share.key( key ) )
			return;

		// Escape closes the picker first; its search, while it has the
		// focus, takes every other key.
		if( m_picker_open && key == ui_key::escape ) {
			close_picker( );
			return;
		}

		if( m_searching )
			return;

		if( control ) {
			if( key == ui_key::z )
				undo( );

			return;
		}

		if( ui_key::character( key ) == 'h' ) {
			toggle_bar( );
			return;
		}

		const float step = shift ? nudge_step_large : nudge_step;

		switch( key ) {
		case ui_key::escape:
			// Escape on the question goes on editing.
			if( m_asking )
				keep_editing( );
			else
				request_cancel( );

			break;
		case ui_key::enter:
		case ui_key::numpad_enter:
			done( );
			break;
		case ui_key::tab:
			select_next( );
			break;
		case ui_key::r:
			reset_selected( );
			break;
		case ui_key::del:
			remove_selected( );
			break;
		case ui_key::left:
			nudge( -step, 0.0f );
			break;
		case ui_key::right:
			nudge( step, 0.0f );
			break;
		case ui_key::up:
			nudge( 0.0f, -step );
			break;
		case ui_key::down:
			nudge( 0.0f, step );
			break;
		default:
			break;
		}
	}

	// the next element drawn, round to the first.
	void HudEditor::select_next( ) {
		let_go( );

		const auto first = static_cast< std::size_t >( selected_slot( ) + 1 );

		for( std::size_t offset = 0; offset < m_item_count; ++offset ) {
			const editor_item_t& next = m_items[ ( first + offset ) % m_item_count ];
			if( next.m_shown ) {
				select( next.m_index );
				return;
			}
		}
	}

	// moves the selected element by pixels, from where it goes when it is still on its way.
	void HudEditor::nudge( float x, float y ) {
		const std::int32_t at = selected_slot( );
		if( at < 0 || m_dragging )
			return;

		const box_t box = target_box( static_cast< std::size_t >( at ) );
		if( box.m_width <= 0.0f )
			return;

		commit( static_cast< std::size_t >( m_selected ), { box.m_x + x, box.m_y + y, box.m_width, box.m_height },
		        merge_t::nudge );
	}
}

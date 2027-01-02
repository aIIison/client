#include "hud_editor.h"

#include "callback.h"
#include "client.h"
#include "components.h"
#include "hud_share.h"
#include "menus/menu_screen.h"
#include "menus/pause_screen.h"
#include "menus/screen.h"
#include "settings/open_settings.h"
#include "text.h"
#include "ui_scale.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstring>

// the HUD layout editor as a whole: setting it up, opening and closing it, its frames and its bar.
// The mouse and the keys are in hud_editor_input.cpp, the edits in hud_editor_edits.cpp, the panels in
// hud_editor_panels.cpp.
namespace p2sr::hud {
	namespace {
		const ui_field_t item_fields[]{
		    { "index", ui_value_t::integer, offsetof( editor_item_t, m_index ), 0 },
		    { "label", ui_value_t::text, offsetof( editor_item_t, m_label ), sizeof( editor_item_t::m_label ) },
		    { "left", ui_value_t::decimal, offsetof( editor_item_t, m_left ), 0 },
		    { "top", ui_value_t::decimal, offsetof( editor_item_t, m_top ), 0 },
		    { "width", ui_value_t::decimal, offsetof( editor_item_t, m_width ), 0 },
		    { "height", ui_value_t::decimal, offsetof( editor_item_t, m_height ), 0 },
		    { "shown", ui_value_t::toggle, offsetof( editor_item_t, m_shown ), 0 },
		    { "selected", ui_value_t::toggle, offsetof( editor_item_t, m_selected ), 0 },
		    { "measured", ui_value_t::toggle, offsetof( editor_item_t, m_measured ), 0 },
		};

		const ui_field_t option_fields[]{
		    { "index", ui_value_t::integer, offsetof( editor_option_t, m_index ), 0 },
		    { "heading", ui_value_t::text, offsetof( editor_option_t, m_heading ),
		      sizeof( editor_option_t::m_heading ) },
		    { "label", ui_value_t::text, offsetof( editor_option_t, m_label ), sizeof( editor_option_t::m_label ) },
		    { "type", ui_value_t::integer, offsetof( editor_option_t, m_type ), 0 },
		    { "on", ui_value_t::toggle, offsetof( editor_option_t, m_on ), 0 },
		    { "value", ui_value_t::text, offsetof( editor_option_t, m_value ), sizeof( editor_option_t::m_value ) },
		    { "lowest", ui_value_t::toggle, offsetof( editor_option_t, m_lowest ), 0 },
		    { "highest", ui_value_t::toggle, offsetof( editor_option_t, m_highest ), 0 },
		    { "choice", ui_value_t::integer, offsetof( editor_option_t, m_choice ), 0 },
		    { "choice_count", ui_value_t::integer, offsetof( editor_option_t, m_choice_count ), 0 },
		    { "choice_0", ui_value_t::text, offsetof( editor_option_t, m_choice_0 ),
		      sizeof( editor_option_t::m_choice_0 ) },
		    { "choice_1", ui_value_t::text, offsetof( editor_option_t, m_choice_1 ),
		      sizeof( editor_option_t::m_choice_1 ) },
		    { "choice_2", ui_value_t::text, offsetof( editor_option_t, m_choice_2 ),
		      sizeof( editor_option_t::m_choice_2 ) },
		    { "choice_3", ui_value_t::text, offsetof( editor_option_t, m_choice_3 ),
		      sizeof( editor_option_t::m_choice_3 ) },
		    { "focused", ui_value_t::toggle, offsetof( editor_option_t, m_focused ), 0 },
		};

		const ui_field_t picker_fields[]{
		    { "element", ui_value_t::integer, offsetof( picker_row_t, m_element ), 0 },
		    { "heading", ui_value_t::toggle, offsetof( picker_row_t, m_heading ), 0 },
		    { "on", ui_value_t::toggle, offsetof( picker_row_t, m_on ), 0 },
		    { "label", ui_value_t::text, offsetof( picker_row_t, m_label ), sizeof( picker_row_t::m_label ) },
		    { "count", ui_value_t::text, offsetof( picker_row_t, m_count ), sizeof( picker_row_t::m_count ) },
		};

		const ui_field_t guide_fields[]{
		    { "vertical", ui_value_t::toggle, offsetof( editor_guide_t, m_vertical ), 0 },
		    { "position", ui_value_t::decimal, offsetof( editor_guide_t, m_position ), 0 },
		};

		bool same( const editor_item_t& a, const editor_item_t& b ) noexcept {
			const bool same_element = a.m_index == b.m_index && std::strcmp( a.m_label, b.m_label ) == 0;
			const bool same_place   = a.m_left == b.m_left && a.m_top == b.m_top;
			const bool same_size    = a.m_width == b.m_width && a.m_height == b.m_height;
			const bool same_state   = a.m_shown == b.m_shown && a.m_selected == b.m_selected &&
			                        a.m_measured == b.m_measured;

			return same_element && same_place && same_size && same_state;
		}

		// a frame's width or height after the UI measured another one. rescaled: the element's size option changed. the
		// UI tweens that, so the frame does too, or goes on as resize( ) sent it. what is in it changes its size
		// frame by frame, and the frame follows at once.
		void follow_size( screen_fade_t& size, float measured, bool rescaled, double now ) noexcept {
			if( !rescaled && size.done( now ) )
				size.settle( measured, now );
			else if( std::fabs( measured - size.m_to ) > 0.5f )
				size.tween( measured, now );
			else
				size.m_to = measured;
		}
	}

	float editor_bar_strip( float screen_width, float screen_height ) noexcept {
		const float dp      = ui_dp_ratio( screen_height );
		const bool  wrapped = screen_width <= editor_bar_wrap_dp * dp;
		return ( wrapped ? editor_bar_wrapped_dp : editor_bar_dp ) * dp;
	}

	bool editor_bar_bottom( const box_t& element, float screen_width, float screen_height ) noexcept {
		const float strip   = editor_bar_strip( screen_width, screen_height );
		const bool  at_low  = element.m_height > 0.0f && element.m_y + element.m_height > screen_height - strip;
		const bool  at_high = element.m_y < strip;

		return !at_low || at_high;
	}

	bool editor_bar_bottom( const box_t* boxes, std::size_t count, float screen_width, float screen_height ) noexcept {
		// how much of each strip the boxes cover, in square pixels.
		const float strip        = editor_bar_strip( screen_width, screen_height );
		const float bottom_strip = screen_height - strip;
		float       top{ }, bottom{ };

		for( std::size_t index = 0; boxes && index < count; ++index ) {
			const box_t& box = boxes[ index ];
			if( !( box.m_width > 0.0f ) || !( box.m_height > 0.0f ) )
				continue;

			// the part of the box on the screen, and how much of it is in either strip.
			const float box_right  = box.m_x + box.m_width;
			const float box_bottom = box.m_y + box.m_height;
			const float width      = std::max( 0.0f, std::min( box_right, screen_width ) - std::max( box.m_x, 0.0f ) );
			const float in_top     = std::min( box_bottom, strip ) - std::max( box.m_y, 0.0f );
			const float in_bottom  = std::min( box_bottom, screen_height ) - std::max( box.m_y, bottom_strip );

			top += width * std::max( 0.0f, in_top );
			bottom += width * std::max( 0.0f, in_bottom );
		}

		return top >= bottom;
	}

	bool editor_handle_hit( const box_t& box, float x, float y, float size ) noexcept {
		if( !( box.m_width > 0.0f ) || !( box.m_height > 0.0f ) )
			return false;

		const float right  = box.m_x + box.m_width;
		const float bottom = box.m_y + box.m_height;
		const float half   = size * 0.5f;

		return std::fabs( x - right ) <= half && std::fabs( y - bottom ) <= half;
	}

	bool editor_options_left( const box_t& element, float screen_width ) noexcept {
		return element.m_width > 0.0f && element.m_x + element.m_width * 0.5f > screen_width * 0.5f;
	}

	// -- setting up --

	HudEditor::HudEditor( ) : SelfAdding{ "hud_editor", stage_t::settings } {
	}

	void HudEditor::install( ) {
		// it moves the HUD's elements, mods' included.
		if( !get< Hud >( ).works( ) )
			return;

		// the most frames there can be, so the list the document binds never moves.
		m_items.assign( max_items, editor_item_t{ } );
		m_sizes.assign( max_items, frame_size_t{ } );

		m_model = ui( ).create_model( model_name );

		if( m_model == invalid_model || !bind_model( ) || !ui( ).add_screen( screen_id, document ) ) {
			fail( "the UI refused its document or data" );
			return;
		}

		// the button beside the HUD's switch in Settings.
		settings::row_tool_t edit{ };
		edit.m_setting     = "feature_hud";
		edit.m_labels[ 0 ] = "Edit layout";
		edit.m_act         = member_callback< &HudEditor::press_edit >;
		edit.m_context     = this;
		edit.m_beside      = true;

		get< settings::OpenSettings >( ).screen( ).set_row_tool( edit );
	}

	bool HudEditor::bind_model( ) {
		model_binder_t bind{ ui( ), m_model, this };

		// the frames and the guides.
		bind.list( "items", item_fields, m_items.data( ), m_item_count );
		bind.list( "guides", guide_fields, m_guides.data( ), m_guide_count );

		// the options panel.
		bind.list( "options", option_fields, m_options.data( ), m_option_count );
		bind.value( "options_shown", m_options_shown );
		bind.value( "options_left", m_options_left );
		bind.value( "options_serial", m_options_serial );

		// the bar.
		bind.value( "has_selection", m_has_selection );
		bind.value( "bar_bottom", m_bar_bottom );
		bind.value( "bar_hidden", m_bar_hidden );
		bind.value( "bar_passive", m_bar_passive );
		bind.value( "layout", m_layout );
		bind.value( "active_layout", m_active_layout );
		bind.value( "selected_label", m_selected_label );
		bind.value( "selected_detail", m_selected_detail );
		bind.value( "asking", m_asking );

		// the bar's switch and its Undo.
		bind.value( "all_layouts", m_all_layouts );
		bind.value( "can_undo", m_can_undo );

		// the picker, its list and its search.
		bind.list( "picker_rows", picker_fields, m_picker.rows( ), *m_picker.row_count( ) );
		bind.value( "picker_shown", m_picker_shown );
		bind.value( "picker_scrolls", m_picker_scrolls );
		bind.value( "picker_empty", m_picker_empty );
		bind.value( "picker_thumb_top", m_picker_thumb_top );
		bind.value( "picker_thumb_size", m_picker_thumb_size );
		bind.value( "picker_query", m_picker_query );

		// what the document asks for.
		bind_events( bind );
		bind.also( bind_share( ) );

		return bind.m_bound;
	}

	bool HudEditor::bind_share( ) {
		share::SharePanel::sources_t sources{ };
		sources.m_ui        = &ui( );
		sources.m_model     = m_model;
		sources.m_kind      = share::kind_t::hud_layout;
		sources.m_version   = share_version;
		sources.m_user_data = client( ).user_data( ).c_str( );

		share::panel_actions_t& actions = sources.m_actions;
		actions.m_name                  = member_callback< &HudEditor::share_name >;
		actions.m_export                = member_callback< &HudEditor::share_export >;
		actions.m_preview               = member_callback< &HudEditor::share_preview >;
		actions.m_keep                  = member_callback< &HudEditor::share_keep >;
		actions.m_drop                  = member_callback< &HudEditor::share_drop >;
		actions.m_opening               = member_callback< &HudEditor::close_picker >;
		actions.m_context               = this;

		return m_share.bind( sources );
	}

	void HudEditor::bind_events( model_binder_t& bind ) {
		// the mouse and the keys.
		bind.event( "press", member_callback< &HudEditor::on_press > );
		bind.event( "move", member_callback< &HudEditor::on_move > );
		bind.event( "release", member_callback< &HudEditor::on_release > );
		bind.event( "key", member_callback< &HudEditor::on_key > );

		// the selected element's buttons.
		bind.event< &HudEditor::undo >( "undo" );
		bind.event< &HudEditor::remove_selected >( "remove" );
		bind.event< &HudEditor::reset_selected >( "reset" );
		bind.event< &HudEditor::apply_all >( "apply_all" );

		// the panels.
		bind_picker_events( bind );
		bind_option_events( bind );

		// the layouts.
		bind.event< &HudEditor::toggle_all_layouts >( "toggle_all_layouts" );
		bind.event< &HudEditor::copy_to_all >( "copy_to_all" );
		bind.event< &HudEditor::reset_all >( "reset_all" );
		bind.event< &HudEditor::on_pick_layout >( "pick_layout" );

		// the bar itself, and the answers to Cancel's question beside Done.
		bind.event< &HudEditor::toggle_bar >( "toggle_bar" );
		bind.event< &HudEditor::done >( "done" );
		bind.event< &HudEditor::request_cancel >( "cancel" );
		bind.event< &HudEditor::cancel >( "discard" );
		bind.event< &HudEditor::keep_editing >( "back" );
	}

	void HudEditor::toggle_all_layouts( ) {
		set_all_layouts( !m_all_layouts );
	}

	void HudEditor::on_pick_layout( std::int32_t layout ) {
		if( layout >= 0 )
			pick_layout( static_cast< layout_id_t >( layout ) );
	}

	void HudEditor::remove( ) {
		// going away, not closing for someone: nothing is called back.
		m_closed = nullptr;

		if( m_open )
			close( false );

		// the panel's values are in our model, so it goes first.
		m_share.unbind( );

		if( m_model != invalid_model )
			ui( ).destroy_model( m_model );

		m_model = invalid_model;
		m_saved = { };
		m_now   = { };
		m_slot_of.clear( );
		m_picker.set_entries( { } );
	}

	// -- opening and closing --

	void HudEditor::press_edit( std::int32_t ) {
		edit_layout( );
	}

	bool HudEditor::edit_layout( ) {
		if( showing( ) )
			return true;

		if( !works( ) )
			return false;

		close_covering_screens( );

		if( open( member_callback< &HudEditor::open_covered_screens >, this ) )
			return true;

		// it didn't open, so the screens come back at once.
		open_covered_screens( false );
		return false;
	}

	void HudEditor::close_covering_screens( ) {
		Ui&                       screens  = ui( );
		pause::PauseScreen&       pause    = get< pause::PauseScreen >( );
		settings::SettingsScreen& settings = get< settings::OpenSettings >( ).screen( );

		// only the main menu's document: the menu stays open for itself, or its frame check would
		// open it again at once.
		m_reopen_menu = screens.showing( menu::MenuScreen::screen_id );

		if( m_reopen_menu )
			screens.close( menu::MenuScreen::screen_id );

		// the pause menu.
		m_reopen_pause = pause.showing( );

		if( m_reopen_pause )
			pause.close( );

		for( Component* const component : client( ).components( ).in_order( ) ) {
			if( ScreenBase* const screen = component->as_screen( ) )
				screen->step_aside( );
		}

		// Settings.
		m_reopen_settings = screens.showing( settings::SettingsScreen::screen_id );

		if( m_reopen_settings )
			settings.close( );
	}

	// the screens it closed come back.
	void HudEditor::open_covered_screens( bool ) {
		// the main menu, only while the game is still at it.
		const bool at_menu = client( ).game_state( ).m_map[ 0 ] == '\0';

		if( m_reopen_menu && at_menu )
			ui( ).open( menu::MenuScreen::screen_id );

		// the pause menu, which closes itself again if the game was resumed meanwhile.
		if( m_reopen_pause )
			get< pause::PauseScreen >( ).open( );

		// Settings.
		if( m_reopen_settings )
			get< settings::OpenSettings >( ).screen( ).open( );

		// the screens over them.
		for( Component* const component : client( ).components( ).in_order( ) ) {
			if( ScreenBase* const screen = component->as_screen( ) )
				screen->come_back( );
		}

		m_reopen_menu     = false;
		m_reopen_pause    = false;
		m_reopen_settings = false;
	}

	bool HudEditor::open( closed_fn_t closed, void* context ) {
		if( m_open )
			return true;

		// what Cancel goes back to: every layout.
		Hud&         hud      = get< Hud >( );
		HudRegistry& elements = hud.registry( );
		capture( m_saved );
		m_now = m_saved;

		// nothing selected or dragged, and only the bar shows.
		m_closed         = closed;
		m_closed_context = context;
		m_selected       = -1;
		m_dragging       = false;
		m_resizing       = false;
		m_guide_count    = 0;
		m_item_count     = 0;
		m_bar_hidden     = false;
		m_picker_open    = false;
		m_searching      = false;
		m_asking         = false;
		m_all_layouts    = false;
		m_slot_of.clear( );

		// on the layout in use.
		hud.set_preview( true );
		m_active_layout = static_cast< std::int32_t >( hud.layout( ) );
		m_layout        = m_active_layout;
		elements.select( hud.layout( ), hud.clock( ), false );

		// the HUD goes back to itself when the screen can't open.
		if( !ui( ).open( screen_id ) && !ui( ).showing( screen_id ) ) {
			hud.set_preview( false );
			elements.apply( );

			return false;
		}

		m_open = true;

		// sizes arrive from the UI's next frames and follow any resize, so
		// it measures every frame, but only while open.
		events( ).add_listener< frame_event_t >( member_callback< &HudEditor::on_frame >, this );

		refresh( );
		describe( );
		publish( );

		return true;
	}

	void HudEditor::done( ) {
		if( !m_open )
			return;

		// an import not kept isn't saved.
		let_go( );
		m_share.close( );
		registry( ).save_file( );
		close( true );
	}

	void HudEditor::cancel( ) {
		if( !m_open )
			return;

		// every layout as it was.
		let_go( );
		m_share.close( );
		restore( m_saved );
		registry( ).save_file( );
		close( false );
	}

	void HudEditor::request_cancel( ) {
		if( !m_open || m_dragging )
			return;

		// an import that was only looked at is no change.
		m_share.close( );

		if( same_layouts( m_now, m_saved ) ) {
			cancel( );
			return;
		}

		// the question is on the bar, so one that is hidden comes back.
		m_asking     = true;
		m_bar_hidden = false;
		describe( );
		publish( );
	}

	void HudEditor::keep_editing( ) {
		m_asking = false;
		publish( );
	}

	void HudEditor::close( bool saved ) {
		// no frames and no screen from here on.
		events( ).remove_listener< frame_event_t >( member_callback< &HudEditor::on_frame >, this );
		ui( ).close( screen_id );

		m_open        = false;
		m_picker_open = false;
		m_searching   = false;
		m_asking      = false;

		// nothing to undo the next time.
		m_undo.clear( );
		m_can_undo = false;
		seal( );

		// back to the layout in use.
		get< Hud >( ).set_preview( false );
		registry( ).apply( );

		// whoever opened the editor comes back, and may open it again.
		const closed_fn_t closed = m_closed;
		m_closed                 = nullptr;

		if( closed )
			closed( m_closed_context, saved );
	}

	void HudEditor::publish( ) {
		ui( ).dirty_all( m_model );
	}

	// -- the frames --

	void HudEditor::show_element( std::size_t index ) {
		const HudRegistry& elements = registry( );
		const bool         live     = m_dragging && static_cast< std::int32_t >( index ) == m_selected;
		registry( ).show( index, live ? m_live : elements.layout( index ), elements.visible( index ) );
	}

	std::int32_t HudEditor::slot( std::size_t index ) const noexcept {
		return index < m_slot_of.size( ) ? m_slot_of[ index ] : -1;
	}

	std::int32_t HudEditor::selected_slot( ) const noexcept {
		return m_selected >= 0 ? slot( static_cast< std::size_t >( m_selected ) ) : -1;
	}

	box_t HudEditor::item_box( std::size_t slot ) const noexcept {
		if( slot >= m_item_count || !m_items[ slot ].m_measured || !m_items[ slot ].m_shown )
			return { };

		const editor_item_t& item = m_items[ slot ];
		return { item.m_left, item.m_top, item.m_width, item.m_height };
	}

	// where the element goes: at the size it tweens to, not the one shown.
	box_t HudEditor::target_box( std::size_t slot ) const noexcept {
		const box_t shown = item_box( slot );
		if( shown.m_width <= 0.0f )
			return shown;

		const std::int32_t  index = m_items[ slot ].m_index;
		const bool          live  = m_dragging && index == m_selected;
		const layout_t      place = live ? m_live : registry( ).layout( static_cast< std::size_t >( index ) );
		const frame_size_t& size  = m_sizes[ slot ];

		return layout_box( place, size.m_width.m_to, size.m_height.m_to, m_screen_width, m_screen_height );
	}

	bool HudEditor::gather( ) {
		const HudRegistry& elements = registry( );
		const std::size_t  count    = elements.count( );
		bool               changed  = false;

		// a mod came or went: every frame starts afresh.
		if( count != m_slot_of.size( ) ) {
			m_slot_of.assign( count, -1 );
			m_item_count = 0;
			changed      = true;

			// Undo learns how a new element is, except from a preview, which isn't kept yet.
			if( !m_previewing )
				capture( m_now );
		}

		for( std::size_t index = 0; index < count; ++index ) {
			if( m_slot_of[ index ] >= 0 || !elements.visible( index ) )
				continue;

			// full: the frames of hidden elements make room.
			if( m_item_count == max_items )
				compact( );

			if( m_item_count == max_items )
				break;

			// an empty frame; refresh( ) measures it.
			m_slot_of[ index ]              = static_cast< std::int32_t >( m_item_count );
			m_items[ m_item_count ]         = { };
			m_items[ m_item_count ].m_index = static_cast< std::int32_t >( index );
			m_sizes[ m_item_count ]         = { };
			++m_item_count;
			changed = true;
		}

		return changed;
	}

	// only the frames of elements shown stay, in their order.
	void HudEditor::compact( ) {
		const HudRegistry& elements = registry( );
		std::size_t        kept     = 0;

		for( std::size_t at = 0; at < m_item_count; ++at ) {
			const auto index = static_cast< std::size_t >( m_items[ at ].m_index );
			if( !elements.visible( index ) ) {
				m_slot_of[ index ] = -1;
				continue;
			}

			m_items[ kept ]    = m_items[ at ];
			m_sizes[ kept ]    = m_sizes[ at ];
			m_slot_of[ index ] = static_cast< std::int32_t >( kept );
			++kept;
		}

		m_item_count = kept;
	}

	void HudEditor::refresh( ) {
		const Hud&         hud      = get< Hud >( );
		const HudRegistry& elements = hud.registry( );
		const double       now      = hud.clock( );
		bool               changed  = gather( );

		// each frame as its element is now.
		for( std::size_t at = 0; at < m_item_count; ++at ) {
			const auto    index = static_cast< std::size_t >( m_items[ at ].m_index );
			editor_item_t item  = m_items[ at ];
			copy_text( item.m_label, elements.element( index )->m_label );
			item.m_shown    = elements.visible( index );
			item.m_selected = static_cast< std::int32_t >( index ) == m_selected;

			// a hidden element's frame stays where it was while it fades out.
			if( item.m_shown )
				measure_item( at, item, now );

			if( !same( item, m_items[ at ] ) ) {
				m_items[ at ] = item;
				changed       = true;
			}
		}

		if( m_selected >= 0 && !elements.visible( static_cast< std::size_t >( m_selected ) ) )
			select( -1 );

		// the bar marks the layout in use, which a mode change may move.
		const auto active = static_cast< std::int32_t >( hud.layout( ) );
		changed           = changed || active != m_active_layout;
		m_active_layout   = active;

		if( !changed )
			return;

		describe( );
		publish( );
	}

	// the UI measures the element as drawn, scaled by its size option about its anchor, which layout_box
	// keeps in place; so a size between two is the drawn box while the scale tweens.
	void HudEditor::measure_item( std::size_t slot, editor_item_t& item, double now ) {
		const HudRegistry& elements = registry( );
		const auto         index    = static_cast< std::size_t >( item.m_index );
		const char* const  id       = elements.element( index )->m_id.c_str( );

		float width{ };
		float height{ };
		float screen_width{ };
		float screen_height{ };

		if( !ui( ).hud_element_size( id, width, height, screen_width, screen_height ) )
			return;

		m_screen_width  = screen_width;
		m_screen_height = screen_height;
		item.m_measured = true;

		// the resize handle sets the resized frame's box itself.
		if( m_resizing && item.m_selected )
			return;

		// the dragged element and one measured for the first time, or since
		// it came back, take their size at once.
		const bool           live   = m_dragging && item.m_selected;
		const editor_item_t& before = m_items[ slot ];
		frame_size_t&        size   = m_sizes[ slot ];

		if( live || !before.m_measured || !before.m_shown ) {
			size.m_width.settle( width, now );
			size.m_height.settle( height, now );
			size.m_measured_width  = width;
			size.m_measured_height = height;
			size.m_rescaled        = false;
		}

		const float scale = scale_of( elements.values( index ) );
		size.m_rescaled   = size.m_rescaled || scale != size.m_scale;
		size.m_scale      = scale;

		// the same measure again says nothing new: the UI hasn't drawn what resize( ) started yet.
		if( width != size.m_measured_width || height != size.m_measured_height ) {
			follow_size( size.m_width, width, size.m_rescaled, now );
			follow_size( size.m_height, height, size.m_rescaled, now );
			size.m_measured_width  = width;
			size.m_measured_height = height;
			size.m_rescaled        = false;
		}

		// the frame around it, where the element sits.
		const layout_t place = live ? m_live : elements.layout( index );
		const box_t    box   = layout_box( place, size.m_width.opacity( now ), size.m_height.opacity( now ), screen_width,
		                                   screen_height );
		item.m_left          = box.m_x;
		item.m_top           = box.m_y;
		item.m_width         = box.m_width;
		item.m_height        = box.m_height;
	}

	// what the bar says and where it goes, and the panels beside it.
	void HudEditor::describe( ) {
		const std::int32_t at  = selected_slot( );
		const bool         any = at >= 0;
		m_has_selection        = any;
		m_picker_shown         = m_picker_open && !m_dragging && !m_bar_hidden;

		if( !any ) {
			// the bar starts on the edge the elements cover less.
			std::array< box_t, max_items > boxes{ };

			for( std::size_t frame = 0; frame < m_item_count; ++frame )
				boxes[ frame ] = item_box( frame );

			m_bar_bottom  = editor_bar_bottom( boxes.data( ), m_item_count, m_screen_width, m_screen_height );
			m_bar_passive = m_bar_hidden;
			describe_options( );

			return;
		}

		// the anchor it is measured from and how far from it, in pixels.
		const auto           index = static_cast< std::size_t >( m_selected );
		const auto           frame = static_cast< std::size_t >( at );
		const editor_item_t& item  = m_items[ frame ];
		const layout_t       place = m_dragging ? m_live : registry( ).layout( index );
		copy_text( m_selected_label, item.m_label );
		std::snprintf( m_selected_detail, sizeof( m_selected_detail ), "%s, %.0f \xC3\x97 %.0f px%s",
		               anchor_label( place.m_anchor ), place.m_x * m_screen_width, place.m_y * m_screen_height,
		               m_all_layouts ? ", all layouts" : "" );

		// out of the element's way.
		m_bar_bottom   = editor_bar_bottom( item_box( frame ), m_screen_width, m_screen_height );
		m_bar_passive  = m_dragging || m_bar_hidden;
		m_options_left = editor_options_left( item_box( frame ), m_screen_width );
		describe_options( );
	}

	// hiding the bar takes the picker and Cancel's question with it.
	void HudEditor::toggle_bar( ) {
		m_bar_hidden  = !m_bar_hidden;
		m_picker_open = m_picker_open && !m_bar_hidden;
		m_asking      = m_asking && !m_bar_hidden;
		describe( );
		publish( );
	}

	void HudEditor::select( std::int32_t index ) {
		const std::int32_t at = index >= 0 ? slot( static_cast< std::size_t >( index ) ) : -1;
		if( at < 0 || !m_items[ static_cast< std::size_t >( at ) ].m_shown )
			index = -1;

		// another element's options start at the top.
		if( index != m_selected ) {
			++m_options_serial;
			m_focused_option = -1;
		}

		// a drag ends with the selection it was about, and so does a run of nudges.
		m_selected = index;
		m_dragging = false;
		m_resizing = false;
		seal( );

		for( std::size_t item = 0; item < m_item_count; ++item )
			m_items[ item ].m_selected = index >= 0 && m_items[ item ].m_index == index;

		describe( );
		publish( );
	}

	void HudEditor::on_frame( const frame_event_t& ) {
		refresh( );
	}
}

#include "settings_screen.h"

#include "elements/number_steps.h"
#include "find_or_add.h"
#include "screen_input.h"
#include "settings_keys.h"
#include "text.h"
#include "ui_scale.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <string>

// the settings screen: its list's document, keyboard and rows, and what a row opens.
namespace p2sr::settings {
	namespace {
		// the row fields RML binds: {{ row.label }}, row.on and so on.
		const ui_field_t row_fields[]{
		    { "id", ui_value_t::integer, offsetof( row_t, m_id ), 0 },
		    { "kind", ui_value_t::integer, offsetof( row_t, m_kind ), 0 },
		    { "type", ui_value_t::integer, offsetof( row_t, m_type ), 0 },
		    { "on", ui_value_t::toggle, offsetof( row_t, m_on ), 0 },
		    { "capturing", ui_value_t::toggle, offsetof( row_t, m_capturing ), 0 },
		    { "conflict", ui_value_t::toggle, offsetof( row_t, m_conflict ), 0 },
		    { "locked", ui_value_t::toggle, offsetof( row_t, m_locked ), 0 },
		    { "index", ui_value_t::integer, offsetof( row_t, m_index ), 0 },
		    { "anchor", ui_value_t::integer, offsetof( row_t, m_anchor ), 0 },
		    { "changed", ui_value_t::toggle, offsetof( row_t, m_changed ), 0 },
		    { "focused", ui_value_t::toggle, offsetof( row_t, m_focused ), 0 },
		    { "number", ui_value_t::decimal, offsetof( row_t, m_number ), 0 },
		    { "minimum", ui_value_t::decimal, offsetof( row_t, m_minimum ), 0 },
		    { "maximum", ui_value_t::decimal, offsetof( row_t, m_maximum ), 0 },
		    { "label", ui_value_t::text, offsetof( row_t, m_label ), sizeof( row_t::m_label ) },
		    { "description", ui_value_t::text, offsetof( row_t, m_description ), sizeof( row_t::m_description ) },
		    { "value", ui_value_t::text, offsetof( row_t, m_value ), sizeof( row_t::m_value ) },
		    { "note", ui_value_t::text, offsetof( row_t, m_note ), sizeof( row_t::m_note ) },
		    { "button", ui_value_t::text, offsetof( row_t, m_button ), sizeof( row_t::m_button ) },
		    { "tag", ui_value_t::text, offsetof( row_t, m_tag ), sizeof( row_t::m_tag ) },
		    { "name", ui_value_t::text, offsetof( row_t, m_name ), sizeof( row_t::m_name ) },
		    { "mark", ui_value_t::text, offsetof( row_t, m_mark ), sizeof( row_t::m_mark ) },
		    { "folded", ui_value_t::toggle, offsetof( row_t, m_folded ), 0 },
		    { "slider", ui_value_t::toggle, offsetof( row_t, m_slider ), 0 },
		    { "favourite", ui_value_t::toggle, offsetof( row_t, m_favourite ), 0 },
		    { "along", ui_value_t::decimal, offsetof( row_t, m_along ), 0 },
		    { "place", ui_value_t::integer, offsetof( row_t, m_place ), 0 },
		    { "tool", ui_value_t::toggle, offsetof( row_t, m_tool ), 0 },
		    { "actions", ui_value_t::integer, offsetof( row_t, m_actions ), 0 },
		    { "action_icon0", ui_value_t::text, offsetof( row_t, m_action_icon0 ), sizeof( row_t::m_action_icon0 ) },
		    { "action_icon1", ui_value_t::text, offsetof( row_t, m_action_icon1 ), sizeof( row_t::m_action_icon1 ) },
		    { "action_tip0", ui_value_t::text, offsetof( row_t, m_action_tip0 ), sizeof( row_t::m_action_tip0 ) },
		    { "action_tip1", ui_value_t::text, offsetof( row_t, m_action_tip1 ), sizeof( row_t::m_action_tip1 ) },
		    { "action_label0", ui_value_t::text, offsetof( row_t, m_action_label0 ), sizeof( row_t::m_action_label0 ) },
		    { "action_label1", ui_value_t::text, offsetof( row_t, m_action_label1 ), sizeof( row_t::m_action_label1 ) },
		    { "colour", ui_value_t::toggle, offsetof( row_t, m_colour ), 0 },
		    { "swatch", ui_value_t::text, offsetof( row_t, m_swatch ), sizeof( row_t::m_swatch ) },
		};

		const ui_field_t section_fields[]{
		    { "index", ui_value_t::integer, offsetof( section_t, m_index ), 0 },
		    { "label", ui_value_t::text, offsetof( section_t, m_label ), sizeof( section_t::m_label ) },
		};

		// Settings > General > Menus: Auto (ui_scale.h) or a fixed size; the stored id is the percent.
		constexpr setting_choice_t interface_scales[]{
		    { "auto", "Auto" },
		    { "80", "80%" },
		    { "90", "90%" },
		    { "100", "100%" },
		    { "110", "110%" },
		    { "125", "125%" },
		    { "150", "150%" },
		};

		constexpr setting_info_t interface_scale_info{ SettingsScreen::interface_scale_setting,
		                                               "client",
		                                               "Interface",
		                                               "Interface scale",
		                                               "How big the menus are.",
		                                               setting_type_t::choice,
		                                               0.0,
		                                               0.0,
		                                               0.0,
		                                               "auto",
		                                               interface_scales,
		                                               sizeof( interface_scales ) / sizeof( interface_scales[ 0 ] ) };

		// the names of the rows on the Favourites page.
		setting_info_t favourites_info( ) {
			setting_info_t info{ };
			info.m_name         = SettingsScreen::favourites_setting;
			info.m_owner        = "client";
			info.m_section      = "Interface";
			info.m_label        = "Favourites";
			info.m_description  = "The settings on the Favourites page.";
			info.m_type         = setting_type_t::text;
			info.m_default_text = "";
			info.m_store        = setting_store_t::state;

			return info;
		}
	}

	SettingsScreen::SettingsScreen( Config& config, Ui& ui )
	    : m_config( config ), m_ui( ui ), m_model( config ), m_page_model( config, true ), m_places( config ) {
	}

	SettingsScreen::~SettingsScreen( ) {
		if( m_listening )
			m_config.remove_listener( member_callback< &SettingsScreen::on_config_changed >, this );
		if( m_handle != invalid_model )
			m_ui.destroy_model( m_handle );
		if( m_frame != invalid_model )
			m_ui.destroy_model( m_frame );
	}

	// a config reload changes many settings, and the list's documents are big: while Settings is closed the
	// list is worked out once, when something next reads it.
	void SettingsScreen::on_config_changed( setting_id_t setting ) {
		if( setting == m_interface_scale )
			apply_interface_scale( );

		// the place editor's "Everywhere else" is the row's own value.
		if( static_cast< std::int32_t >( setting ) == m_places.owner( ) )
			m_places.refresh( );

		// the open picker shows its row's colour (its Reset, a bind).
		m_colours.refresh( );

		show_changes( );
	}

	void SettingsScreen::set_game_rows( GameRows* rows ) {
		m_model.set_game_rows( rows );
		m_page_model.set_game_rows( rows );
		show_changes( );
	}

	void SettingsScreen::game_rows_changed( ) {
		show_changes( );
	}

	void SettingsScreen::show_changes( ) {
		// the few rows of a page with its own document show it at once while that page shows.
		if( !m_ui.showing( screen_id ) ) {
			m_stale = true;
			publish_page_rows( );
			return;
		}

		m_model.rebuild( );
		publish( );
	}

	// the chosen percent, 0 for Auto (atoi of "auto").
	void SettingsScreen::apply_interface_scale( ) const {
		const std::int32_t percent = std::atoi( m_config.text( m_interface_scale ) );
		g_ui_scale_percent.store( percent, std::memory_order_relaxed );
	}

	void SettingsScreen::refresh( ) {
		if( !m_stale )
			return;

		m_stale = false;
		if( m_model.game_rows( ) )
			m_model.game_rows( )->refresh( );

		m_model.rebuild( );
	}

	// -- what shows --

	void SettingsScreen::dirty( const char* name ) {
		if( m_handle != invalid_model )
			m_ui.dirty( m_handle, name );
	}

	void SettingsScreen::publish_when_installed( ) {
		if( m_handle != invalid_model )
			publish( );
	}

	void SettingsScreen::publish( ) {
		// the navigation first: the list page's place is one in it.
		publish_navigation( );
		m_section      = m_search.searching( ) ? -1 : m_model.selected( );
		m_list_page    = nav_place( true, m_model.page( ) );
		m_empty        = m_model.empty( );
		m_jump_section = m_model.jump_section( );
		m_jump_row     = m_model.jump_row( );
		m_jump_serial  = m_model.jump_serial( );
		m_jump_instant = m_model.jump_instant( );
		m_capturing    = shown_model( ).capturing( );

		// the serial after where it jumps.
		constexpr const char* names[]{ "rows", "sections", "section", "list_page", "empty",
		                               "jump_section", "jump_row", "jump_instant", "jump_serial", "capturing", "highlight" };
		for( const char* name : names )
			m_ui.dirty( m_handle, name );

		// not while an added page shows.
		if( m_ui.showing( screen_id ) )
			unfold_in_navigation( m_list_page, *m_model.section_count( ) );

		publish_bars( );
		publish_page_rows( );
		publish_picked( shown_model( ) );
		publish_preview( );
		publish_search( );
	}

	void SettingsScreen::publish_picked( SettingsModel& model ) {
		// a page prepares its rows while the list shows.
		const bool list = m_ui.showing( screen_id );
		if( list && &model != &m_model )
			return;

		// the list always has one, its first unless another was picked.
		if( list && !model.focused_row( ) && model.focus_edge( -1 ) )
			model.set_focus( model.focused( ), false );

		const row_t* row = model.focused_row( );
		m_picked         = row ? row->m_id : -1;
		copy_text( m_about_label, row ? row->m_label : "" );
		copy_text( m_about_text, row ? row->m_description : "" );
		publish_hints( row );

		dirty( "picked" );
		publish_frame( );
	}

	// only the keys that do something on the picked row (row_action).
	void SettingsScreen::publish_hints( const row_t* row ) {
		const bool setting = row && row->is( row_kind_t::setting ) && !row->m_locked;
		const auto type    = [ row ]( setting_type_t wanted ) {
            return row->m_type == static_cast< std::int32_t >( wanted );
		};

		const char* key  = "Enter";
		const char* does = "";
		if( row && row->is( row_kind_t::fold ) )
			does = row->m_on ? "Close" : "Open";
		else if( setting && row->m_type < 0 )
			does = row->m_action_label0;
		else if( setting && row->m_colour )
			does = "Choose";
		else if( setting && type( setting_type_t::key ) )
			does = "Set the key";
		else if( setting && type( setting_type_t::toggle ) )
			does = "Switch";
		else if( setting && ( type( setting_type_t::integer ) || type( setting_type_t::decimal ) ||
		                      type( setting_type_t::choice ) ) ) {
			key  = "\xE2\x86\x90\xE2\x86\x92";
			does = "Change";
		}

		copy_text( m_about_key, *does ? key : "" );
		copy_text( m_about_does, does );
		m_about_resets = setting && !row->m_tool;
		m_about_menu   = setting && row->m_menu;
	}

	void SettingsScreen::publish_frame( ) {
		if( m_frame != invalid_model )
			m_ui.dirty_all( m_frame );
	}

	void SettingsScreen::set_preview( const char* setting, const char* source, std::int32_t side ) {
		m_preview_setting = setting;
		m_preview_side    = side;
		copy_text( m_preview, source );
		dirty( "preview" );
		dirty( "preview_side" );
		publish_preview( );
	}

	void SettingsScreen::publish_preview( ) {
		m_preview_shown = m_preview[ 0 ] && m_model.lists( m_config.find( m_preview_setting.c_str( ) ) );
		dirty( "preview_shown" );
	}

	void SettingsScreen::set_version( const char* version ) {
		// without what a build adds after a "+".
		const std::string shown = std::string{ "v" } + ( version ? version : "" );
		copy_text( m_version, shown.substr( 0, shown.find( '+' ) ) );
		publish_frame( );
	}

	// -- the keyboard --

	void SettingsScreen::key( std::int32_t key, bool shift, bool control ) {
		// a text field's keys are its own, but for Escape. the open colour picker takes every key but its
		// fields' (Tab between them).
		const bool field = key == m_field_key;
		m_field_key      = -1;
		if( m_colours.showing( ) || trial_key( key ) )
			return;

		if( key == ui_key::escape ) {
			if( !close_innermost( ) )
				close( );

			return;
		}

		if( field || rows_covered( ) || match_key( key ) )
			return;

		if( !control )
			row_key( key, shift );
		else if( key == ui_key::z )
			on_undo( );
	}

	bool SettingsScreen::rows_covered( ) const noexcept {
		return m_model.capturing( ) || m_page_model.capturing( ) || m_values.showing( ) || m_places.showing( ) ||
		       m_colours.showing( );
	}

	// the innermost thing first.
	bool SettingsScreen::close_innermost( ) {
		if( shown_model( ).capturing( ) ) {
			shown_model( ).cancel_capture( );
			publish( );
		}
		else if( m_values.showing( ) )
			m_values.close( );
		else if( m_places.showing( ) )
			m_places.close( );
		else if( m_search.searching( ) )
			end_search( );
		else
			return false;

		return true;
	}

	void SettingsScreen::row_key( std::int32_t key, bool shift ) {
		take_highlight( );

		switch( key ) {
		case ui_key::up:
		case ui_key::down:
			m_model.move_focus( key == ui_key::up ? -1 : 1 );
			break;

		case ui_key::home:
		case ui_key::end:
			m_model.focus_edge( key == ui_key::home ? -1 : 1 );
			break;

		case ui_key::page_up:
		case ui_key::page_down:
			turn_section( key == ui_key::page_up ? -1 : 1 );
			return;

		default:
			if( passed_over( m_model, key ) || !row_action( m_model, key, shift ) )
				return;
		}

		publish( );
	}

	bool SettingsScreen::passed_over( const SettingsModel& model, std::int32_t key ) const noexcept {
		const bool sideways = key == ui_key::left || key == ui_key::right;
		return sideways && !model.showing_focus( ) && model.focused( ) == m_passed;
	}

	void SettingsScreen::take_row( setting_id_t setting ) {
		m_passed = invalid_setting;
		m_taken  = setting == invalid_setting ? -1 : static_cast< std::int32_t >( setting );
		dirty( "taken" );
	}

	bool SettingsScreen::row_action( SettingsModel& model, std::int32_t key, bool shift ) {
		const setting_id_t setting = model.focused( );
		if( setting == invalid_setting )
			return false;

		switch( key ) {
		case ui_key::left:
		case ui_key::right:
			step_row( model, setting, key == ui_key::left ? -1 : 1, shift );
			return true;

		case ui_key::del:
			model.reset( setting );
			return true;

		case ui_key::enter:
		case ui_key::numpad_enter:
		case ui_key::space:
			if( !shift )
				return enter_row( model, setting );

			m_menu.open( setting );
			return false;

		default:
			return false;
		}
	}

	// Left turns a switch off and Right on; a number or a choice moves a step, or ten with shift. an Advanced row
	// closes and opens.
	void SettingsScreen::step_row( SettingsModel& model, setting_id_t setting, std::int32_t direction, bool shift ) {
		const bool     fold = fold_row( setting );
		setting_type_t type{ setting_type_t::toggle };
		if( !fold && !model.type( setting, type ) )
			return;

		if( type != setting_type_t::toggle ) {
			model.step( setting, direction * ( shift ? large_steps : 1.0 ) );
			return;
		}

		if( model.buttons_only( setting ) || model.on( setting ) == ( direction > 0 ) )
			return;

		if( fold )
			model.fold( setting );
		else
			model.toggle( setting );
	}

	// a switch turns and a key row waits for its key; a list or the picker opens over the rows, which stay.
	bool SettingsScreen::enter_row( SettingsModel& model, setting_id_t setting ) {
		if( fold_row( setting ) )
			return model.fold( setting );

		setting_type_t type{ };
		const auto     owner = static_cast< std::int32_t >( setting );
		if( !model.type( setting, type ) )
			return false;

		if( type == setting_type_t::toggle ) {
			model.toggle( setting );
			return true;
		}

		if( type == setting_type_t::key ) {
			model.begin_capture( setting );
			return true;
		}

		if( type == setting_type_t::choice )
			m_dropdown.open( owner );
		else if( model.colour_format( setting ) != colour_format_t::none )
			m_colours.open( owner );

		return false;
	}

	void SettingsScreen::turn_section( std::int32_t direction ) {
		// the next section on the page scrolls into view; past the page's ends another page shows.
		const std::int32_t next  = m_model.selected( ) + direction;
		const auto         count = static_cast< std::int32_t >( *m_model.section_count( ) );
		if( next >= 0 && next < count )
			m_model.select( static_cast< std::size_t >( next ) );
		else if( !turn_past( direction ) )
			return;

		m_search.clear( );
		m_highlight = -1;
		m_model.focus_section( static_cast< std::size_t >( m_model.selected( ) ) );
		publish( );
	}

	// the next page in the navigation from its first section, or the previous from its last.
	bool SettingsScreen::turn_past( std::int32_t direction ) {
		const std::int32_t place = nav_place( true, m_model.page( ) ) + direction;
		if( place < 0 || place >= static_cast< std::int32_t >( m_nav_count ) )
			return false;

		const nav_target_t& target = m_nav_targets[ static_cast< std::size_t >( place ) ];
		if( !target.m_list ) {
			turn_to( place, direction );
			return false;
		}

		turn_list_page( target.m_index );
		if( direction < 0 )
			m_model.select( *m_model.section_count( ) - 1, true );

		return true;
	}

	bool SettingsScreen::turn_list_page( std::size_t page ) {
		if( !m_model.select_page( page ) )
			return false;

		turn_page( m_handle );
		return true;
	}

	void SettingsScreen::press_row( setting_id_t setting, std::int32_t button, float x ) {
		// a page's own row: that page's focus moves there too.
		SettingsModel& model = shown_model( );
		model.set_focus( setting, false );
		if( &model == &m_page_model && m_page_press )
			m_page_press( m_page_press_context, setting );

		// the keys go on from here, not from the row the search opened.
		if( m_highlight != static_cast< std::int32_t >( setting ) )
			m_highlight = -1;

		// the wheel may have brought it under a pointer that didn't move.
		hover_row( setting );

		if( button == 0 )
			take_row( setting );

		m_menu.press( setting, button, x );
		publish( );
	}

	void SettingsScreen::turn_favourite( setting_id_t row ) {
		m_model.turn_favourite( row );

		// a row leaves the Favourites page: the page fades in without it.
		if( m_ui.showing( screen_id ) && m_model.page( ) >= 0 &&
		    m_model.lists_favourites( static_cast< std::size_t >( m_model.page( ) ) ) )
			turn_page( m_handle );

		publish_when_installed( );
	}

	// -- installing --

	bool SettingsScreen::install( ) {
		if( m_handle != invalid_model )
			return true;

		m_interface_scale = find_or_add( m_config, interface_scale_info );
		apply_interface_scale( );

		const setting_id_t favourites = find_or_add( m_config, favourites_info( ) );
		m_model.set_favourites( favourites );
		m_page_model.set_favourites( favourites );

		m_model.rebuild( );
		m_handle = m_ui.create_model( "settings" );
		if( m_handle == invalid_model )
			return false;

		const bool bound = bind_model( ) && bind_frame( );

		// changes made elsewhere (a mod, a console command) show up too.
		m_listening = m_config.add_listener( member_callback< &SettingsScreen::on_config_changed >, this );

		const bool added = bound && m_ui.add_screen( screen_id, document );
		publish( );

		return added;
	}

	// a choice row's dropdown picks through the model, as the rows' other controls do.
	Dropdown::source_t SettingsScreen::dropdown_source( ) {
		Dropdown::source_t dropdown{ };
		dropdown.m_fill    = member_callback< &SettingsScreen::fill_choices >;
		dropdown.m_pick    = member_callback< &SettingsScreen::on_choose >;
		dropdown.m_context = this;

		return dropdown;
	}

	bool SettingsScreen::fill_choices( std::int32_t owner, Dropdown& list ) {
		const auto        setting = static_cast< setting_id_t >( owner );
		const std::size_t count   = m_model.choice_count( setting );
		const std::size_t current = m_model.current_choice( setting );

		for( std::size_t index = 0; index < count; ++index )
			list.add( m_model.choice_label( setting, index ).c_str( ), index == current );

		return count > 0;
	}

	void SettingsScreen::on_choose( std::int32_t owner, std::size_t index ) {
		m_model.choose( static_cast< setting_id_t >( owner ), index );
		publish( );
	}

	// a colour row's picker reads and stores through the model, as the rows' other controls do.
	ColourPicker::source_t SettingsScreen::colour_source( ) {
		ColourPicker::source_t colours{ };
		colours.m_read    = member_callback< &SettingsScreen::read_colour >;
		colours.m_apply   = member_callback< &SettingsScreen::apply_colour >;
		colours.m_context = this;

		return colours;
	}

	bool SettingsScreen::read_colour( std::int32_t owner, rgba_t& colour, colour_format_t& format, bool& alpha ) {
		const auto setting = static_cast< setting_id_t >( owner );
		format             = m_model.colour_format( setting );

		return !m_model.locked( setting ) && m_model.colour( setting, colour, alpha );
	}

	void SettingsScreen::apply_colour( std::int32_t owner, const rgba_t& colour ) {
		m_model.set_colour( static_cast< setting_id_t >( owner ), colour );
		publish( );
	}

	bool SettingsScreen::bind_model( ) {
		model_binder_t bind{ m_ui, m_handle, this };

		// the rows, and where the list is.
		bind.list( "rows", row_fields, m_model.rows( ), *m_model.listed_count( ) );
		bind.list( "page_rows", row_fields, m_page_model.rows( ), *m_page_model.listed_count( ) );
		bind.list( "sections", section_fields, m_model.sections( ), *m_model.section_count( ) );
		bind.value( "section", m_section );
		bind.value( "list_page", m_list_page );
		bind.value( "empty", m_empty );
		bind.value( "jump_section", m_jump_section );
		bind.value( "jump_row", m_jump_row );
		bind.value( "jump_serial", m_jump_serial );
		bind.value( "jump_instant", m_jump_instant );
		bind.value( "highlight", m_highlight );
		bind.value( "picked", m_picked );
		bind.value( "taken", m_taken );
		bind.value( "capturing", m_capturing );
		bind.value( "page_settling", m_page_settling );
		bind.value( "preview", m_preview );
		bind.value( "preview_side", m_preview_side );
		bind.value( "preview_shown", m_preview_shown );

		bind_popups( bind );

		// each event edits the model, then the screen shows the result.
		bind_row_events( bind );
		bind_capture_events( bind );
		bind_screen_events( bind );
		bind_bars( bind );

		return bind.m_bound;
	}

	// what stands around every page's rows has a model of its own.
	bool SettingsScreen::bind_frame( ) {
		m_frame = m_ui.create_model( frame_model_name );
		if( m_frame == invalid_model )
			return false;

		model_binder_t bind{ m_ui, m_frame, this };
		bind.value( "version", m_version );
		bind.value( "about_label", m_about_label );
		bind.value( "about_text", m_about_text );
		bind.value( "about_key", m_about_key );
		bind.value( "about_does", m_about_does );
		bind.value( "about_resets", m_about_resets );
		bind.value( "about_menu", m_about_menu );
		bind.value( "over_game", m_over_game );
		bind.also( m_backdrop.bind( m_ui, m_frame ) );

		return bind.m_bound;
	}

	// the navigation, the search and what a row opens bind themselves.
	void SettingsScreen::bind_popups( model_binder_t& bind ) {
		bind.also( bind_navigation( m_handle ) );
		bind.also( bind_search( m_handle ) );
		bind.also( m_dropdown.bind( m_ui, m_handle, dropdown_source( ) ) );
		bind.also( m_colours.bind( m_ui, m_handle, colour_source( ) ) );
		bind.also( m_menu.bind( m_ui, m_handle ) );
		bind.also( m_values.bind( m_ui, m_handle ) );
		bind.also( m_places.bind( m_ui, m_handle ) );
	}

	// -- the rows' events --

	void SettingsScreen::bind_row_events( model_binder_t& bind ) {
		bind.event< &SettingsScreen::on_section >( "section" );
		bind.event< &SettingsScreen::on_spied >( "spied" );
		bind.event< &SettingsScreen::on_toggle >( "toggle" );

		// a tool row's button: Save and Load beside a slot.
		bind.event< &SettingsScreen::on_tool_action >( "tool_action" );
		bind.event< &SettingsScreen::on_set >( "set" );
		bind.event< &SettingsScreen::on_step >( "step" );
		bind.event< &SettingsScreen::on_slide >( "slide" );
		bind.event< &SettingsScreen::on_reset >( "reset" );
	}

	// a switch, or an Advanced row.
	void SettingsScreen::on_toggle( setting_id_t setting ) {
		if( fold_row( setting ) )
			shown_model( ).fold( setting );
		else
			m_model.toggle( setting );

		publish( );
	}

	void SettingsScreen::on_tool_action( setting_id_t setting, std::int32_t action ) {
		m_model.act( setting, action );
		publish( );
	}

	void SettingsScreen::on_set( setting_id_t setting, const char* text ) {
		m_model.set_value( setting, text );
		publish( );
	}

	void SettingsScreen::on_step( setting_id_t setting, control_steps_t steps ) {
		m_model.step( setting, steps.m_count );
		publish( );
	}

	void SettingsScreen::on_slide( setting_id_t setting, float place ) {
		if( m_model.slide( setting, place ) )
			publish( );
	}

	void SettingsScreen::on_reset( setting_id_t setting ) {
		m_model.reset( setting );
		publish( );
	}

	// picking a section ends a search and the highlight, and scrolls to it.
	void SettingsScreen::on_section( std::size_t section ) {
		const bool other = static_cast< std::int32_t >( section ) != m_model.selected( );
		if( !m_model.select( section ) )
			return;

		// another section by the mouse: its first row is picked, without a scroll of its own.
		if( other && m_model.focus_section( section ) )
			m_model.set_focus( m_model.focused( ), false );

		m_search.clear( );
		m_highlight = -1;
		publish( );
	}

	// the section the list's scroll shows: only the navigation changes.
	void SettingsScreen::on_spied( std::size_t section ) {
		if( m_search.searching( ) || !m_model.spied( section ) )
			return;

		m_section = m_model.selected( );
		dirty( "section" );
	}

	// a key row binds on the rows that show it: the list's, or a page's (a mod's keys on Mods).
	void SettingsScreen::bind_capture_events( model_binder_t& bind ) {
		bind.event< &SettingsScreen::on_capture >( "capture" );
		bind.event< &SettingsScreen::on_clear >( "clear" );

		// the capture's key, mouse button or wheel notch (ui_capture), and its Cancel.
		bind.event( "captured", member_callback< &SettingsScreen::on_captured > );
		bind.event< &SettingsScreen::on_cancel >( "cancel" );
	}

	void SettingsScreen::on_capture( setting_id_t setting ) {
		shown_model( ).begin_capture( setting );
		publish( );
	}

	void SettingsScreen::on_clear( setting_id_t setting ) {
		shown_model( ).clear_key( setting );
		publish( );
	}

	void SettingsScreen::on_captured( const char* const* arguments, std::size_t count ) {
		SettingsModel& model = shown_model( );
		if( !model.capturing( ) )
			return;

		model.capture_key( key_from_capture( arguments, count ) );
		publish( );
	}

	void SettingsScreen::on_cancel( ) {
		shown_model( ).cancel_capture( );
		publish( );
	}

	// -- the screen's events --

	void SettingsScreen::bind_screen_events( model_binder_t& bind ) {
		// Escape clears a search, or else leaves the screen; a capture takes its keys before they get here.
		bind.event< &SettingsScreen::key >( "key" );
		bind.event< &SettingsScreen::field_key >( "field_key" );

		// a press on a row: the keyboard's row, and the right button's menu. the pointer over one: set_page_hover.
		bind.event< &SettingsScreen::press_row >( "row_press" );
		bind.event< &SettingsScreen::hover_row >( "row_hover" );
		bind.event< &SettingsScreen::on_reset_section >( "reset_section" );
		bind.event< &SettingsScreen::close >( "close" );
		bind.event< &SettingsScreen::on_heading_button >( "heading_button" );
	}

	void SettingsScreen::on_reset_section( std::size_t heading ) {
		if( shown_model( ).reset_section( heading ) )
			publish( );
	}

	void SettingsScreen::on_heading_button( const char* section ) {
		for( const heading_action_t& action : m_heading_actions ) {
			if( action.m_open && std::strcmp( action.m_section, section ) == 0 ) {
				action.m_open( action.m_context );
				return;
			}
		}
	}

	// -- the headings and the tools' rows --

	bool SettingsScreen::set_heading_button( const char* section, const char* label, open_fn_t open, void* context ) {
		if( !section || !section[ 0 ] )
			return false;

		// its own slot, else a free one.
		heading_action_t* slot{ };
		for( heading_action_t& action : m_heading_actions ) {
			if( action.m_open && std::strcmp( action.m_section, section ) == 0 ) {
				slot = &action;
				break;
			}

			if( !action.m_open && !slot )
				slot = &action;
		}

		if( !slot )
			return false;

		const char* shown = open ? label : "";
		if( !m_model.set_heading_button( section, shown ) || !m_page_model.set_heading_button( section, shown ) )
			return false;

		copy_text( slot->m_section, section );
		slot->m_open    = open;
		slot->m_context = context;

		publish_when_installed( );

		return true;
	}

	bool SettingsScreen::set_row_tool( const row_tool_t& tool ) {
		if( !m_model.set_row_tool( tool ) || !m_page_model.set_row_tool( tool ) )
			return false;

		publish_when_installed( );
		return true;
	}

	void SettingsScreen::refresh_tools( ) {
		if( m_handle != invalid_model && m_ui.showing( screen_id ) && m_model.tools_changed( ) ) {
			m_model.rebuild( );
			publish( );
		}

		if( m_page_model.tools_changed( ) )
			publish_page_rows( );
	}

	// -- opening and closing --

	bool SettingsScreen::open( ) {
		if( !open_somewhere( ) )
			show_picture( );

		return open_list( );
	}

	bool SettingsScreen::open_somewhere( ) const {
		if( m_ui.showing( screen_id ) )
			return true;

		for( std::size_t index = 0; index < m_page_count; ++index ) {
			if( m_ui.showing( m_pages[ index ].m_screen ) )
				return true;
		}

		return false;
	}

	void SettingsScreen::show_picture( ) {
		m_over_game = m_in_map && m_in_map( m_in_map_context );

		if( m_over_game )
			m_backdrop.clear( );
		else
			m_backdrop.show( nullptr );

		publish_frame( );
	}

	bool SettingsScreen::open_list( ) {
		m_search.clear( );
		m_highlight = -1;
		m_model.set_focus( m_model.focused( ), false );
		take_row( invalid_setting );
		m_model.forget_undo( );

		// the game's values may have changed since.
		m_stale = true;
		refresh( );
		publish( );
		unfold_in_navigation( m_list_page, *m_model.section_count( ) );

		const bool opened = m_ui.open( screen_id );
		publish_picked( m_model );

		return opened;
	}

	void SettingsScreen::close( ) {
		end_search( );
		m_model.cancel_capture( );
		if( m_page_model.capturing( ) )
			m_page_model.cancel_capture( );

		// a video mode not kept goes back.
		if( m_model.game_rows( ) )
			m_model.game_rows( )->revert_video( );

		close_popups( );
		m_ui.close( screen_id );
	}

	void SettingsScreen::close_popups( ) {
		m_dropdown.close( );
		m_colours.close( );
		m_menu.close( );
		m_values.close( );
		m_places.close( );
	}

	// -- the binds --

	void SettingsScreen::edit_values( setting_id_t setting, bind_kind_t kind ) {
		if( !( m_model.offers( setting ) & row_offer::value_bind ) )
			return;

		// a game option's number, as its row shows it.
		value_row_t number{ };
		if( game_row( setting ) ) {
			if( m_model.game_rows( )->value_row( setting - game_row_base, number ) )
				m_values.open( number, kind );

			return;
		}

		const setting_info_t* info = m_config.info( setting );
		if( !info )
			return;

		m_values.open( { info->m_name, info->m_label, info->m_minimum, info->m_maximum,
		                 shown_model( ).stored( setting ), info->m_type == setting_type_t::integer },
		               kind );
	}

	bool SettingsScreen::press_value( bind_kind_t kind, const value_pair_t& pair, bool pressed ) {
		const setting_id_t id = m_config.find( pair.m_name.c_str( ) );
		double             value{ };
		if( id == invalid_setting || !( m_model.offers( id ) & row_offer::value_bind ) )
			return false;

		// a press that changes nothing.

		if( !settings::press_value( kind, pair, shown_model( ).stored( id ), pressed, value ) )
			return true;

		const bool done = m_model.set_value( id, value_text( value ).c_str( ) );
		if( done && m_handle != invalid_model && m_ui.showing( screen_id ) )
			publish( );

		return done;
	}

	bool SettingsScreen::toggle( const char* setting ) {
		const setting_id_t id = setting ? m_config.find( setting ) : invalid_setting;
		if( id == invalid_setting || !( m_model.offers( id ) & row_offer::toggle_bind ) )
			return false;

		const bool done = m_model.toggle( id );
		if( done && m_handle != invalid_model && m_ui.showing( screen_id ) )
			publish( );

		return done;
	}
}

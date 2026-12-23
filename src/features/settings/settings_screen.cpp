#include "settings_screen.h"

#include "elements/number_steps.h"
#include "screen_input.h"
#include "settings_keys.h"
#include "text.h"
#include "ui_scale.h"

#include <algorithm>
#include <cstddef>
#include <cstdlib>
#include <cstring>
#include <utility>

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
		    { "range", ui_value_t::text, offsetof( row_t, m_range ), sizeof( row_t::m_range ) },
		    { "note", ui_value_t::text, offsetof( row_t, m_note ), sizeof( row_t::m_note ) },
		    { "button", ui_value_t::text, offsetof( row_t, m_button ), sizeof( row_t::m_button ) },
		    { "tag", ui_value_t::text, offsetof( row_t, m_tag ), sizeof( row_t::m_tag ) },
		    { "image", ui_value_t::text, offsetof( row_t, m_image ), sizeof( row_t::m_image ) },
		    { "seg", ui_value_t::integer, offsetof( row_t, m_seg ), 0 },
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

		const ui_field_t page_fields[]{
		    { "index", ui_value_t::integer, offsetof( page_t, m_index ), 0 },
		    { "id", ui_value_t::text, offsetof( page_t, m_id ), sizeof( page_t::m_id ) },
		    { "label", ui_value_t::text, offsetof( page_t, m_label ), sizeof( page_t::m_label ) },
		};

		const ui_field_t result_fields[]{
		    { "index", ui_value_t::integer, offsetof( search_result_t, m_index ), 0 },
		    { "kind", ui_value_t::integer, offsetof( search_result_t, m_kind ), 0 },
		    { "label", ui_value_t::text, offsetof( search_result_t, m_label ), sizeof( search_result_t::m_label ) },
		    { "description", ui_value_t::text, offsetof( search_result_t, m_description ),
		      sizeof( search_result_t::m_description ) },
		    { "turned", ui_value_t::toggle, offsetof( search_result_t, m_turned ), 0 },
		};

		const ui_field_t section_fields[]{
		    { "index", ui_value_t::integer, offsetof( section_t, m_index ), 0 },
		    { "label", ui_value_t::text, offsetof( section_t, m_label ), sizeof( section_t::m_label ) },
		};

		// Settings > General > Interface: Auto (ui_scale.h) or a
		// fixed size; the stored id is the percent.
		constexpr setting_choice_t interface_scales[]{
		    { "auto", "Auto" }, { "80", "80%" },   { "90", "90%" },   { "100", "100%" },
		    { "110", "110%" },  { "125", "125%" }, { "150", "150%" },
		};

		constexpr setting_info_t interface_scale_info{
		    SettingsScreen::interface_scale_setting,
		    "client",
		    "Interface",
		    "Interface scale",
		    "How big the menus and screens are. Auto sizes them to the window.",
		    setting_type_t::choice,
		    0.0,
		    0.0,
		    0.0,
		    "auto",
		    interface_scales,
		    sizeof( interface_scales ) / sizeof( interface_scales[ 0 ] ) };

		setting_id_t argument_setting( const char* const* arguments, std::size_t count ) {
			std::int32_t id{ };
			return argument_number( arguments, count, id ) && id >= 0 ? static_cast< setting_id_t >( id )
			                                                          : invalid_setting;
		}
	}

	SettingsScreen::SettingsScreen( Config& config, Ui& ui )
	    : m_config( config ), m_ui( ui ), m_model( config ), m_page_model( config, true ), m_places( config ) {
	}

	SettingsScreen::~SettingsScreen( ) {
		if( m_listening )
			m_config.remove_listener( &on_config_changed, this );
		if( m_handle != invalid_model )
			m_ui.destroy_model( m_handle );
	}

	// a setting changed: the list shows it at once while Settings shows, else
	// it's worked out once when something next reads it. a config
	// reload changes many settings, and the list's documents are big. A game
	// page's few rows show it at once while that page shows.
	void SettingsScreen::on_config_changed( void* context, setting_id_t setting ) {
		auto* screen = static_cast< SettingsScreen* >( context );
		if( setting == screen->m_interface_scale )
			screen->apply_interface_scale( );
		// the place editor's "Everywhere else" is the row's own value.
		if( static_cast< std::int32_t >( setting ) == screen->m_places.owner( ) )
			screen->m_places.refresh( );
		// the open picker shows its row's colour (its Reset, a bind).
		screen->m_colours.refresh( );
		if( !screen->m_ui.showing( screen_id ) ) {
			screen->m_stale = true;
			screen->publish_page_rows( );
			return;
		}

		screen->m_model.rebuild( );
		screen->publish( );
	}

	// the chosen percent, 0 for Auto (atoi of "auto").
	void SettingsScreen::apply_interface_scale( ) const {
		ui_scale_percent.store( std::atoi( m_config.text( m_interface_scale ) ), std::memory_order_relaxed );
	}

	setting_id_t SettingsScreen::place_tag( const char* name, char* tag, std::size_t size ) const {
		const setting_id_t setting = name ? m_config.find( name ) : invalid_setting;
		if( setting == invalid_setting || !( m_model.offers( setting, tag, size ) & row_offer::places ) )
			return invalid_setting;

		return setting;
	}

	void SettingsScreen::refresh( ) {
		if( !m_stale )
			return;

		m_stale = false;
		m_model.rebuild( );
	}

	void SettingsScreen::publish_page_rows( ) {
		if( m_handle == invalid_model || !page_shown( ) )
			return;

		m_page_model.rebuild( );
		m_ui.dirty( m_handle, "page_rows" );
	}

	SettingsModel& SettingsScreen::shown_model( ) noexcept {
		const bool page = page_shown( );
		return page ? m_page_model : m_model;
	}

	bool SettingsScreen::page_shown( ) const {
		return m_page_screen[ 0 ] && m_ui.showing( m_page_screen );
	}

	bool SettingsScreen::show_page_rows( const char* id, const page_slot_t* slots, std::size_t count,
	                                     const char* owner ) {
		// the page's own screen shows the rows: an added page's, or the
		// Session settings panel's.
		m_page_screen[ 0 ] = '\0';
		for( std::size_t index = 0; id && index < m_page_count; ++index ) {
			if( std::strcmp( m_pages[ index ].m_id, id ) == 0 )
				copy_text( m_page_screen, m_pages[ index ].m_screen );
		}
		if( id && std::strcmp( id, session_page_id ) == 0 )
			copy_text( m_page_screen, session_screen_id );
		m_page_model.set_page_slots( slots, count );
		const bool shown = m_page_model.show_page( id, owner );
		if( m_handle != invalid_model )
			m_ui.dirty( m_handle, "page_rows" );
		return shown;
	}

	void SettingsScreen::page_entries( const char* id, search_add_fn_t add, void* sink ) const {
		m_page_model.search_entries( id, add, sink );
	}

	void SettingsScreen::hold_page_rows( std::int32_t kept ) {
		m_page_settling = true;
		m_page_hold     = 2;
		m_page_kept     = kept;
		if( m_handle != invalid_model ) {
			m_ui.dirty( m_handle, "page_settling" );
			m_ui.dirty( m_handle, "page_kept" );
		}
	}

	void SettingsScreen::settle_page_rows( ) {
		if( !m_page_settling || --m_page_hold > 0 )
			return;

		m_page_settling = false;
		if( m_handle != invalid_model )
			m_ui.dirty( m_handle, "page_settling" );
	}

	void SettingsScreen::focus_page_row( setting_id_t setting, bool shown ) {
		if( m_page_model.focused( ) == setting &&
		    m_page_model.showing_focus( ) == ( shown && setting != invalid_setting ) )
			return;

		m_page_model.set_focus( setting, shown );
		if( m_handle != invalid_model )
			m_ui.dirty( m_handle, "page_rows" );
	}

	void SettingsScreen::highlight_page_row( setting_id_t setting ) {
		// the list's own highlight is the list's while it shows.
		const std::int32_t highlight = setting == invalid_setting ? -1 : static_cast< std::int32_t >( setting );
		if( m_ui.showing( screen_id ) || m_highlight == highlight )
			return;

		m_highlight = highlight;
		if( m_handle != invalid_model )
			m_ui.dirty( m_handle, "highlight" );
	}

	bool SettingsScreen::move_page_focus( std::int32_t direction ) {
		if( !m_page_model.move_focus( direction ) )
			return false;

		m_ui.dirty( m_handle, "page_rows" );
		return true;
	}

	bool SettingsScreen::page_focus_edge( std::int32_t direction ) {
		if( !m_page_model.focus_edge( direction ) )
			return false;

		m_ui.dirty( m_handle, "page_rows" );
		return true;
	}

	bool SettingsScreen::page_row_key( std::int32_t key, bool shift ) {
		// the page moved the focus there with its keys, so it shows.
		const setting_id_t setting = m_page_model.focused( );
		if( setting == invalid_setting )
			return false;

		m_page_model.set_focus( setting, true );
		if( row_action( m_page_model, key, shift ) )
			publish( );
		return true;
	}

	void SettingsScreen::publish( ) {
		m_section = m_search.searching( ) ? -1 : m_model.selected( );
		publish_navigation( );
		m_list_page    = nav_place( m_model.page( ) );
		m_jump_section = m_model.jump_section( );
		m_jump_row     = m_model.jump_row( );
		m_jump_serial  = m_model.jump_serial( );
		m_jump_instant = m_model.jump_instant( );
		m_capturing    = shown_model( ).capturing( );

		m_ui.dirty( m_handle, "rows" );
		m_ui.dirty( m_handle, "sections" );
		m_ui.dirty( m_handle, "section" );
		m_ui.dirty( m_handle, "list_page" );
		m_ui.dirty( m_handle, "jump_section" );
		m_ui.dirty( m_handle, "jump_row" );
		m_ui.dirty( m_handle, "jump_instant" );
		m_ui.dirty( m_handle, "jump_serial" );
		m_ui.dirty( m_handle, "capturing" );
		m_ui.dirty( m_handle, "highlight" );
		publish_page_rows( );
		publish_search( );
	}

	void SettingsScreen::publish_search( ) {
		m_truncated = m_search.truncated( );
		m_found     = *m_search.result_count( ) > 0;
		m_by_place  = m_search.by_place( );
		copy_text( m_query, m_search.query( ) );
		const ui_model_t searcher = m_searcher != invalid_model ? m_searcher : m_handle;
		for( navigation_t& slot : m_navigation ) {
			if( slot.m_model == invalid_model || !slot.m_search )
				continue;

			const bool searching = m_search.searching( ) && slot.m_model == searcher;
			const bool started   = searching && !slot.m_searching;
			if( slot.m_searching != searching )
				m_ui.dirty( slot.m_model, "searching" );
			slot.m_searching = searching;
			if( slot.m_model != searcher )
				continue;

			// its list keeps every row it had (SettingsSearch::rows): hidden
			// with the search, changed in place by the next one. A key that
			// finds the same matches changes nothing in it.
			if( searching && ( started || m_search.changed( ) || slot.m_results != m_search.rows( ) ) ) {
				slot.m_results = m_search.rows( );
				m_ui.dirty( slot.m_model, "results" );
			}
			m_ui.dirty( slot.m_model, "query" );
			m_ui.dirty( slot.m_model, "truncated" );
			m_ui.dirty( slot.m_model, "found" );
			m_ui.dirty( slot.m_model, "by_place" );
		}
	}

	bool SettingsScreen::add_search_source( const char* id, const search_source_t& source ) {
		for( std::size_t index = 0; id && index < m_page_count; ++index ) {
			if( std::strcmp( m_pages[ index ].m_id, id ) == 0 ) {
				m_search_sources[ index ] = source;
				return true;
			}
		}

		return false;
	}

	void SettingsScreen::set_query( const char* query ) {
		const bool stale = m_stale;
		refresh( );
		// every page in the navigation's order. a list page's results carry
		// -1 - its index as their page.
		publish_navigation( );
		std::array< search_page_t, layout_page_count + max_pages > pages{ };
		for( std::size_t place = 0; place < m_nav_count; ++place ) {
			const nav_target_t& target = m_nav_targets[ place ];
			if( !target.m_list ) {
				pages[ place ] = { m_pages[ target.m_index ].m_label, static_cast< std::int32_t >( target.m_index ),
				                   m_search_sources[ target.m_index ] };
				continue;
			}

			search_source_t source{ };
			source.m_entries = []( void* context, search_add_fn_t add, void* sink ) {
				const list_source_t& list = *static_cast< const list_source_t* >( context );
				list.m_screen->m_model.search_entries( list.m_page, add, sink );
			};
			m_list_sources[ target.m_index ] = { this, target.m_index };
			source.m_context                 = &m_list_sources[ target.m_index ];
			pages[ place ]                   = { m_model.pages( )[ target.m_index ].m_label,
			                                     -1 - static_cast< std::int32_t >( target.m_index ), source };
		}

		const bool was = m_search.searching( );
		m_search.run( query, pages.data( ), m_nav_count, m_by_place );
		if( m_search.searching( ) )
			m_highlight = -1;
		if( m_handle == invalid_model )
			return;
		if( stale ) {
			publish( );
			return;
		}

		// only what the search shows changes: a key never makes the page's
		// rows or the navigation read again. Starting or ending one
		// hides or shows the rows ("searching") and the section's highlight.
		publish_search( );
		if( was != m_search.searching( ) ) {
			m_section = m_search.searching( ) ? -1 : m_model.selected( );
			m_ui.dirty( m_handle, "section" );
			m_ui.dirty( m_handle, "highlight" );
		}
	}

	void SettingsScreen::set_by_place( bool on ) {
		m_by_place = on;
		set_query( m_search.query( ) );
	}

	void SettingsScreen::end_search( ) {
		if( !m_search.searching( ) )
			return;

		m_search.clear( );
		m_by_place = false;
		if( m_handle != invalid_model )
			publish( );
	}

	void SettingsScreen::key( std::int32_t key, bool shift ) {
		// a text field's keys are its own, but for Escape. The open colour
		// picker takes every key but its fields' (Tab between them).
		const bool field = key == m_field_key;
		m_field_key      = -1;
		if( m_colours.showing( ) )
			return;
		if( key != ui_key::escape ) {
			if( !field && !m_model.capturing( ) && !m_values.showing( ) && !m_places.showing( ) &&
			    !m_search.searching( ) )
				row_key( key, shift );
			return;
		}

		if( m_model.capturing( ) ) {
			m_model.cancel_capture( );
			publish( );
		} else if( m_values.showing( ) ) {
			m_values.close( );
		} else if( m_places.showing( ) ) {
			m_places.close( );
		} else if( m_search.searching( ) ) {
			end_search( );
		} else {
			close( );
		}
	}

	void SettingsScreen::row_key( std::int32_t key, bool shift ) {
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
			if( !row_action( m_model, key, shift ) )
				return;
		}

		publish( );
	}

	bool SettingsScreen::row_action( SettingsModel& model, std::int32_t key, bool shift ) {
		// the rest act on the focused row; a press first shows which.
		const setting_id_t    setting = model.focused( );
		const setting_info_t* info    = m_config.info( setting );
		if( !info )
			return false;
		if( !model.showing_focus( ) ) {
			model.set_focus( setting, true );
			return true;
		}

		const bool enter = key == ui_key::enter || key == ui_key::numpad_enter || key == ui_key::space;
		if( key == ui_key::left || key == ui_key::right ) {
			const std::int32_t direction = key == ui_key::left ? -1 : 1;
			if( info->m_type == setting_type_t::toggle ) {
				if( !model.buttons_only( setting ) && model.on( setting ) != ( direction > 0 ) )
					model.toggle( setting );
			} else {
				model.step( setting, direction * ( shift ? large_steps : 1.0 ) );
			}
		} else if( key == ui_key::del ) {
			model.reset( setting );
		} else if( enter && shift ) {
			m_menu.open( setting );
			return false;
		} else if( enter && info->m_type == setting_type_t::toggle ) {
			model.toggle( setting );
		} else if( enter && info->m_type == setting_type_t::choice ) {
			m_dropdown.open( static_cast< std::int32_t >( setting ) );
			return false;
		} else if( enter && model.colour_format( setting ) != colour_format_t::none ) {
			m_colours.open( static_cast< std::int32_t >( setting ) );
			return false;
		} else if( enter && info->m_type == setting_type_t::key ) {
			model.begin_capture( setting );
		} else {
			return false;
		}

		return true;
	}

	void SettingsScreen::turn_section( std::int32_t direction ) {
		// the next section on the page scrolls into view; past the page's
		// ends the next page in the navigation from its first section, or
		// the previous from its last.
		const std::int32_t next = m_model.selected( ) + direction;
		const std::int32_t sections{ static_cast< std::int32_t >( *m_model.section_count( ) ) };
		if( next >= 0 && next < sections ) {
			m_model.select( static_cast< std::size_t >( next ) );
		} else {
			const std::int32_t place = nav_place( m_model.page( ) ) + direction;
			if( place < 0 || place >= static_cast< std::int32_t >( m_nav_count ) )
				return;
			const nav_target_t& target = m_nav_targets[ static_cast< std::size_t >( place ) ];
			if( !target.m_list ) {
				show( static_cast< std::int32_t >( target.m_index ),
				      direction < 0 ? std::max( m_pages[ target.m_index ].m_sections - 1, 0 ) : 0 );
				return;
			}
			turn_list_page( target.m_index );
			if( direction < 0 )
				m_model.select( *m_model.section_count( ) - 1, true );
		}

		m_search.clear( );
		m_highlight = -1;
		m_model.focus_section( static_cast< std::size_t >( m_model.selected( ) ) );
		publish( );
	}

	bool SettingsScreen::turn_list_page( std::size_t page ) {
		if( !m_model.select_page( page ) )
			return false;

		turn_page( m_handle );
		return true;
	}

	void SettingsScreen::press_row( setting_id_t setting, std::int32_t button ) {
		// a game page's row: that page's focus moves there too.
		SettingsModel& model = shown_model( );
		model.set_focus( setting, false );
		if( &model == &m_page_model && m_page_press )
			m_page_press( m_page_press_context, setting );
		m_menu.press( setting, button );
		publish( );
	}

	void SettingsScreen::search_key( std::int32_t key ) {
		m_field_key                  = key;
		const search_result_t* first = m_search.first_match( );
		if( ( key == ui_key::enter || key == ui_key::numpad_enter ) && first )
			open_result( static_cast< std::size_t >( first->m_index ) );
	}

	bool SettingsScreen::open_result( std::size_t index ) {
		const search_result_t* found = m_search.match( index );
		if( !found )
			return false;

		const search_result_t result = *found;
		m_search.clear( );
		m_highlight = -1;

		// a row of the list: its page, scrolled to its row, highlighted.
		if( result.m_page < 0 )
			return reveal_setting( static_cast< setting_id_t >( result.m_item ) );

		publish( );
		const search_source_t& source = m_search_sources[ static_cast< std::size_t >( result.m_page ) ];
		return source.m_show ? source.m_show( source.m_context, result.m_section_index, result.m_item )
		                     : show( result.m_page );
	}

	bool SettingsScreen::reveal_setting( setting_id_t setting ) {
		m_search.clear( );
		if( !m_ui.showing( screen_id ) && !show( -1 ) )
			return false;
		const std::int32_t page = m_model.page( );
		if( !m_model.reveal( setting ) )
			return false;
		if( m_model.page( ) != page )
			turn_page( m_handle );

		m_highlight = static_cast< std::int32_t >( setting );
		publish( );
		return true;
	}

	void SettingsScreen::publish_navigation( ) {
		// the list's pages and the added ones, in nav_order (the order they
		// were added in, for those it doesn't tell apart).
		decltype( m_nav )         nav{ };
		decltype( m_nav_targets ) targets{ };
		std::size_t               count = 0;
		for( std::size_t index = 0; index < m_model.page_count( ); ++index ) {
			page_t& page = nav[ count ];
			copy_text( page.m_id, m_model.pages( )[ index ].m_id );
			copy_text( page.m_label, m_model.pages( )[ index ].m_label );
			copy_text( page.m_screen, screen_id );
			targets[ count++ ] = { true, index };
		}
		for( std::size_t index = 0; index < m_page_count; ++index ) {
			nav[ count ]       = m_pages[ index ];
			targets[ count++ ] = { false, index };
		}
		for( std::size_t place = 1; place < count; ++place ) {
			for( std::size_t at = place; at > 0 && nav_rank( nav[ at - 1 ].m_id ) > nav_rank( nav[ at ].m_id ); --at ) {
				std::swap( nav[ at - 1 ], nav[ at ] );
				std::swap( targets[ at - 1 ], targets[ at ] );
			}
		}
		for( std::size_t place = 0; place < count; ++place )
			nav[ place ].m_index = static_cast< std::int32_t >( place );

		m_nav_targets = targets;
		// the same pages again change nothing: every page's document lists
		// them, so each would read them again.
		if( count == m_nav_count && std::memcmp( nav.data( ), m_nav.data( ), count * sizeof( page_t ) ) == 0 )
			return;

		m_nav       = nav;
		m_nav_count = count;
		for( const navigation_t& slot : m_navigation ) {
			if( slot.m_model != invalid_model )
				m_ui.dirty( slot.m_model, "pages" );
		}
	}

	std::int32_t SettingsScreen::nav_place( std::int32_t list_page ) const noexcept {
		for( std::size_t place = 0; place < m_nav_count; ++place ) {
			if( m_nav_targets[ place ].m_list &&
			    static_cast< std::int32_t >( m_nav_targets[ place ].m_index ) == list_page )
				return static_cast< std::int32_t >( place );
		}

		return -1;
	}

	SettingsScreen::navigation_t* SettingsScreen::slot_of( ui_model_t model ) noexcept {
		for( navigation_t& slot : m_navigation ) {
			if( slot.m_model == model )
				return &slot;
		}

		return nullptr;
	}

	bool SettingsScreen::add_page( const char* id, const char* label, const char* screen ) {
		if( !id || !id[ 0 ] || !label || !label[ 0 ] || !screen || !screen[ 0 ] )
			return false;

		std::size_t index = 0;
		while( index < m_page_count && std::strcmp( m_pages[ index ].m_id, id ) != 0 )
			++index;
		if( index == m_page_count ) {
			if( m_page_count >= max_pages )
				return false;

			m_pages[ index ]         = { };
			m_pages[ index ].m_index = static_cast< std::int32_t >( index );
			copy_text( m_pages[ index ].m_id, id );
			++m_page_count;
		}
		copy_text( m_pages[ index ].m_label, label );
		copy_text( m_pages[ index ].m_screen, screen );
		publish_navigation( );

		return true;
	}

	bool SettingsScreen::bind_navigation( ui_model_t model ) {
		navigation_t* slot = slot_of( invalid_model );
		if( model == invalid_model || !slot )
			return false;

		const auto open_list = []( void* context, const char* const*, std::size_t ) {
			static_cast< SettingsScreen* >( context )->show( -1 );
		};
		// the navigation's place: a list page or an added one.
		const auto open_page = []( void* context, const char* const* arguments, std::size_t count ) {
			auto*        screen = static_cast< SettingsScreen* >( context );
			std::int32_t page{ };
			if( !argument_number( arguments, count, page ) || page < 0 )
				return;
			if( static_cast< std::size_t >( page ) >= screen->m_nav_count )
				return;
			const nav_target_t& target = screen->m_nav_targets[ static_cast< std::size_t >( page ) ];
			if( target.m_list )
				screen->show_list_page( target.m_index );
			else
				screen->show( static_cast< std::int32_t >( target.m_index ) );
		};
		// the event names no model, so its context is the slot.
		const auto open_subsection = []( void* context, const char* const* arguments, std::size_t count ) {
			const navigation_t& slot = *static_cast< navigation_t* >( context );
			std::int32_t        subsection{ };
			if( argument_number( arguments, count, subsection ) )
				slot.m_screen->set_subsection( slot.m_model, subsection );
		};
		const auto spied = []( void* context, const char* const* arguments, std::size_t count ) {
			const navigation_t& slot = *static_cast< navigation_t* >( context );
			std::int32_t        subsection{ };
			if( argument_number( arguments, count, subsection ) )
				slot.m_screen->spy_subsection( slot.m_model, subsection );
		};
		*slot      = { this, invalid_model, 0, false, false, { 0, -1, 0, false }, 0, false };
		bool bound = m_ui.bind_list( model, "pages", page_fields, sizeof( page_fields ) / sizeof( page_fields[ 0 ] ),
		                             m_nav.data( ), sizeof( page_t ), &m_nav_count ) &&
		             m_ui.bind_integer( model, "subsection", &slot->m_subsection ) &&
		             m_ui.bind_toggle( model, "turned", &slot->m_turned ) &&
		             m_ui.bind_event( model, "settings", open_list, this ) &&
		             m_ui.bind_event( model, "page", open_page, this ) &&
		             m_ui.bind_event( model, "subsection", open_subsection, slot );
		// the list's own model scrolls by its own (SettingsModel's jump).
		if( model != m_handle )
			bound = bound && m_ui.bind_integer( model, "jump_section", &slot->m_jump.m_section ) &&
			        m_ui.bind_integer( model, "jump_row", &slot->m_jump.m_row ) &&
			        m_ui.bind_integer( model, "jump_serial", &slot->m_jump.m_serial ) &&
			        m_ui.bind_toggle( model, "jump_instant", &slot->m_jump.m_instant ) &&
			        m_ui.bind_event( model, "spied", spied, slot );
		if( bound )
			slot->m_model = model;

		return bound;
	}

	bool SettingsScreen::bind_search( ui_model_t model ) {
		navigation_t* slot = model != invalid_model ? slot_of( model ) : nullptr;
		if( !slot )
			return false;

		// Enter changes the field too, once search_key has opened the match.
		const auto search = []( void* context, const char* const* arguments, std::size_t count ) {
			if( count > 1 && std::strcmp( arguments[ 1 ], "1" ) == 0 )
				return;
			const navigation_t& slot  = *static_cast< navigation_t* >( context );
			slot.m_screen->m_searcher = slot.m_model;
			slot.m_screen->set_query( count > 0 ? arguments[ 0 ] : "" );
		};
		const auto result = []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t index{ };
			if( argument_number( arguments, count, index ) && index >= 0 )
				static_cast< SettingsScreen* >( context )->open_result( static_cast< std::size_t >( index ) );
		};
		// Enter in the field opens the first match.
		const auto key = []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t pressed{ };
			if( argument_number( arguments, count, pressed ) )
				static_cast< SettingsScreen* >( context )->search_key( pressed );
		};
		slot->m_results   = 0;
		slot->m_searching = false;
		slot->m_search =
		    m_ui.bind_list( model, "results", result_fields, sizeof( result_fields ) / sizeof( result_fields[ 0 ] ),
		                    m_search.results( ), sizeof( search_result_t ), &slot->m_results ) &&
		    m_ui.bind_text( model, "query", m_query, sizeof( m_query ) ) &&
		    m_ui.bind_toggle( model, "searching", &slot->m_searching ) &&
		    m_ui.bind_toggle( model, "truncated", &m_truncated ) && m_ui.bind_toggle( model, "found", &m_found ) &&
		    m_ui.bind_toggle( model, "by_place", &m_by_place ) && m_ui.bind_event( model, "search", search, slot ) &&
		    m_ui.bind_event( model, "result", result, this ) && m_ui.bind_event( model, "search_key", key, this ) &&
		    m_ui.bind_event(
		        model, "by_place",
		        []( void* context, const char* const*, std::size_t ) {
			        const navigation_t& slot  = *static_cast< navigation_t* >( context );
			        slot.m_screen->m_searcher = slot.m_model;
			        slot.m_screen->set_by_place( !slot.m_screen->m_by_place );
		        },
		        slot );
		return slot->m_search;
	}

	void SettingsScreen::unbind_navigation( ui_model_t model ) noexcept {
		navigation_t* slot = model != invalid_model ? slot_of( model ) : nullptr;
		if( slot )
			slot->m_model = invalid_model;
		if( m_searcher == model )
			m_searcher = invalid_model;
	}

	void SettingsScreen::set_subsection( ui_model_t model, std::int32_t subsection, std::int32_t row, bool instant ) {
		navigation_t* slot = model != invalid_model ? slot_of( model ) : nullptr;
		if( !slot || subsection < 0 )
			return;

		end_search( );
		slot->m_subsection = subsection;
		m_ui.dirty( model, "subsection" );
		jump( *slot, subsection, row, instant );
	}

	void SettingsScreen::spy_subsection( ui_model_t model, std::int32_t subsection ) {
		navigation_t* slot = model != invalid_model ? slot_of( model ) : nullptr;
		if( !slot || subsection < 0 || m_search.searching( ) || slot->m_subsection == subsection )
			return;

		slot->m_subsection = subsection;
		m_ui.dirty( model, "subsection" );
	}

	void SettingsScreen::jump( navigation_t& slot, std::int32_t subsection, std::int32_t row, bool instant ) {
		slot.m_jump = { subsection, row, slot.m_jump.m_serial + 1, instant };
		m_ui.dirty( slot.m_model, "jump_section" );
		m_ui.dirty( slot.m_model, "jump_row" );
		m_ui.dirty( slot.m_model, "jump_instant" );
		m_ui.dirty( slot.m_model, "jump_serial" );
	}

	page_jump_t SettingsScreen::page_jump( ui_model_t model ) noexcept {
		const navigation_t* slot = model != invalid_model ? slot_of( model ) : nullptr;
		return slot ? slot->m_jump : page_jump_t{ };
	}

	bool SettingsScreen::set_page_sections( const char* id, std::int32_t count ) {
		for( std::size_t index = 0; id && index < m_page_count; ++index ) {
			if( std::strcmp( m_pages[ index ].m_id, id ) == 0 ) {
				m_pages[ index ].m_sections = count > 0 ? count : 0;
				return true;
			}
		}

		return false;
	}

	bool SettingsScreen::turn_from( const char* id, std::int32_t direction ) {
		std::size_t place = 0;
		while( id && place < m_nav_count &&
		       ( m_nav_targets[ place ].m_list || std::strcmp( m_nav[ place ].m_id, id ) != 0 ) )
			++place;
		if( !id || place == m_nav_count || direction == 0 )
			return false;

		return turn_to( static_cast< std::int32_t >( place ) + ( direction > 0 ? 1 : -1 ), direction );
	}

	bool SettingsScreen::turn_to( std::int32_t place, std::int32_t direction ) {
		if( place < 0 || place >= static_cast< std::int32_t >( m_nav_count ) )
			return false;

		const nav_target_t& target = m_nav_targets[ static_cast< std::size_t >( place ) ];
		if( target.m_list )
			return direction < 0 ? show_list_end( target.m_index ) : show_list_page( target.m_index );

		const std::int32_t sections = m_pages[ target.m_index ].m_sections;
		return show( static_cast< std::int32_t >( target.m_index ), direction < 0 && sections > 0 ? sections - 1 : 0 );
	}

	bool SettingsScreen::show_list_end( std::size_t page ) {
		if( !show_list_page( page ) || *m_model.section_count( ) == 0 )
			return false;

		m_model.select( *m_model.section_count( ) - 1, true );
		m_model.focus_section( static_cast< std::size_t >( m_model.selected( ) ) );
		publish( );
		return true;
	}

	void SettingsScreen::turn_page( ui_model_t model ) {
		navigation_t* slot = model != invalid_model ? slot_of( model ) : nullptr;
		if( !slot )
			return;

		slot->m_turned = !slot->m_turned;
		m_ui.dirty( model, "turned" );
	}

	std::int32_t SettingsScreen::subsection( ui_model_t model ) noexcept {
		const navigation_t* slot = model != invalid_model ? slot_of( model ) : nullptr;
		return slot ? slot->m_subsection : -1;
	}

	bool SettingsScreen::select_section( const char* label ) {
		refresh( );
		const std::int32_t shown = m_model.page( );
		for( std::size_t page = 0; label && page < m_model.page_count( ); ++page ) {
			const bool turn = static_cast< std::int32_t >( page ) != m_model.page( );
			if( turn && !m_model.select_page( page ) )
				continue;
			for( std::size_t index = 0; index < *m_model.section_count( ); ++index ) {
				if( std::strcmp( m_model.sections( )[ index ].m_label, label ) == 0 && m_model.select( index, turn ) ) {
					m_search.clear( );
					m_highlight = -1;
					if( static_cast< std::int32_t >( page ) != shown )
						turn_page( m_handle );
					publish( );
					return true;
				}
			}
		}
		if( shown >= 0 && m_model.page( ) != shown )
			m_model.select_page( static_cast< std::size_t >( shown ) );

		return false;
	}

	bool SettingsScreen::show_list_page( std::size_t page ) {
		refresh( );
		if( page >= m_model.page_count( ) )
			return false;
		if( m_ui.showing( screen_id ) ) {
			end_search( );
			m_highlight = -1;
			if( static_cast< std::int32_t >( page ) != m_model.page( ) )
				turn_list_page( page );
			else
				m_model.select( 0 );
			publish( );
			return true;
		}

		m_model.select_page( page );
		return show( -1 );
	}

	bool SettingsScreen::show( std::int32_t page, std::int32_t subsection ) {
		if( page < -1 || page >= static_cast< std::int32_t >( m_page_count ) )
			return false;

		close( );
		for( std::size_t index = 0; index < m_page_count; ++index )
			m_ui.close( m_pages[ index ].m_screen );
		// every page's model, since the navigation doesn't say which model is
		// which page's: a page left behind starts at its first one again.
		// the page itself fades in, so its rows don't as well.
		if( page >= 0 && m_pages[ static_cast< std::size_t >( page ) ].m_sections > 0 )
			subsection = std::min( subsection, m_pages[ static_cast< std::size_t >( page ) ].m_sections - 1 );
		for( navigation_t& slot : m_navigation ) {
			if( slot.m_model == invalid_model || slot.m_model == m_handle || subsection < 0 )
				continue;

			slot.m_subsection = subsection;
			m_ui.dirty( slot.m_model, "subsection" );
			jump( slot, subsection, -1, true );
		}

		return page < 0 ? open( ) : m_ui.open( m_pages[ static_cast< std::size_t >( page ) ].m_screen );
	}

	bool SettingsScreen::install( ) {
		if( m_handle != invalid_model )
			return true;

		m_interface_scale = m_config.find( interface_scale_setting );
		if( m_interface_scale == invalid_setting )
			m_interface_scale = m_config.add( interface_scale_info );
		apply_interface_scale( );

		m_model.rebuild( );
		m_handle = m_ui.create_model( "settings" );
		if( m_handle == invalid_model )
			return false;

		// a choice row's dropdown picks and steps through the model, as the
		// rows' other controls do.
		Dropdown::source_t dropdown{ };
		dropdown.m_fill = []( void* context, std::int32_t owner, Dropdown& list ) {
			const SettingsModel& model   = static_cast< SettingsScreen* >( context )->m_model;
			const auto           setting = static_cast< setting_id_t >( owner );
			const std::size_t    count   = model.choice_count( setting );
			const std::size_t    current = model.current_choice( setting );
			for( std::size_t index = 0; index < count; ++index )
				list.add( model.choice_label( setting, index ), index == current );
			return count > 0;
		};
		dropdown.m_pick = []( void* context, std::int32_t owner, std::size_t index ) {
			auto* screen = static_cast< SettingsScreen* >( context );
			screen->m_model.choose( static_cast< setting_id_t >( owner ), index );
			screen->publish( );
		};
		dropdown.m_step = []( void* context, std::int32_t owner, std::int32_t direction ) {
			auto* screen = static_cast< SettingsScreen* >( context );
			screen->m_model.step( static_cast< setting_id_t >( owner ), direction );
			screen->publish( );
		};
		dropdown.m_context = this;

		// a colour row's picker reads and stores through the model, as the
		// rows' other controls do.
		ColourPicker::source_t colours{ };
		colours.m_read = []( void* context, std::int32_t owner, rgba_t& colour, colour_format_t& format, bool& alpha ) {
			const SettingsModel& model   = static_cast< SettingsScreen* >( context )->m_model;
			const auto           setting = static_cast< setting_id_t >( owner );
			format                       = model.colour_format( setting );
			return !model.locked( setting ) && model.colour( setting, colour, alpha );
		};
		colours.m_apply = []( void* context, std::int32_t owner, const rgba_t& colour ) {
			auto* screen = static_cast< SettingsScreen* >( context );
			screen->m_model.set_colour( static_cast< setting_id_t >( owner ), colour );
			screen->publish( );
		};
		colours.m_context = this;

		bool bound = m_ui.bind_list( m_handle, "rows", row_fields, sizeof( row_fields ) / sizeof( row_fields[ 0 ] ),
		                             m_model.rows( ), sizeof( row_t ), m_model.listed_count( ) ) &&
		             m_ui.bind_list( m_handle, "page_rows", row_fields,
		                             sizeof( row_fields ) / sizeof( row_fields[ 0 ] ), m_page_model.rows( ),
		                             sizeof( row_t ), m_page_model.listed_count( ) ) &&
		             m_ui.bind_list( m_handle, "sections", section_fields,
		                             sizeof( section_fields ) / sizeof( section_fields[ 0 ] ), m_model.sections( ),
		                             sizeof( section_t ), m_model.section_count( ) ) &&
		             m_ui.bind_integer( m_handle, "section", &m_section ) &&
		             m_ui.bind_integer( m_handle, "list_page", &m_list_page ) &&
		             m_ui.bind_integer( m_handle, "jump_section", &m_jump_section ) &&
		             m_ui.bind_integer( m_handle, "jump_row", &m_jump_row ) &&
		             m_ui.bind_integer( m_handle, "jump_serial", &m_jump_serial ) &&
		             m_ui.bind_toggle( m_handle, "jump_instant", &m_jump_instant ) &&

		             m_ui.bind_integer( m_handle, "highlight", &m_highlight ) &&
		             m_ui.bind_toggle( m_handle, "capturing", &m_capturing ) &&
		             m_ui.bind_toggle( m_handle, "page_settling", &m_page_settling ) &&
		             m_ui.bind_integer( m_handle, "page_kept", &m_page_kept ) && bind_navigation( m_handle ) &&
		             bind_search( m_handle ) && m_dropdown.bind( m_ui, m_handle, dropdown ) &&
		             m_colours.bind( m_ui, m_handle, colours ) && m_menu.bind( m_ui, m_handle ) &&
		             m_values.bind( m_ui, m_handle ) && m_places.bind( m_ui, m_handle );

		// each event edits the model, then the screen shows the result.
		const auto event = [ this, &bound ]( const char* name, ui_event_fn_t callback ) {
			bound = bound && m_ui.bind_event( m_handle, name, callback, this );
		};
		// picking a section ends a search and the highlight, and scrolls to it.
		event( "section", []( void* context, const char* const* arguments, std::size_t count ) {
			auto*        screen = static_cast< SettingsScreen* >( context );
			std::int32_t section{ };
			if( !argument_number( arguments, count, section ) || section < 0 )
				return;
			// another section by the mouse: the keyboard starts at its top again.
			if( section != screen->m_model.selected( ) )
				screen->m_model.set_focus( invalid_setting, false );
			if( screen->m_model.select( static_cast< std::size_t >( section ) ) ) {
				screen->m_search.clear( );
				screen->m_highlight = -1;
				screen->publish( );
			}
		} );
		// the section the list's scroll shows: only the navigation changes.
		event( "spied", []( void* context, const char* const* arguments, std::size_t count ) {
			auto*        screen = static_cast< SettingsScreen* >( context );
			std::int32_t section{ };
			if( screen->m_search.searching( ) || !argument_number( arguments, count, section ) || section < 0 ||
			    !screen->m_model.spied( static_cast< std::size_t >( section ) ) )
				return;
			screen->m_section = screen->m_model.selected( );
			screen->m_ui.dirty( screen->m_handle, "section" );
		} );
		event( "toggle", []( void* context, const char* const* arguments, std::size_t count ) {
			auto* screen = static_cast< SettingsScreen* >( context );
			screen->m_model.toggle( argument_setting( arguments, count ) );
			screen->publish( );
		} );
		// a tool row's button: Save and Load beside a slot.
		event( "tool_action", []( void* context, const char* const* arguments, std::size_t count ) {
			auto*        screen = static_cast< SettingsScreen* >( context );
			std::int32_t action{ };
			if( argument_number( arguments, count, action, 1 ) )
				screen->m_model.act( argument_setting( arguments, count ), action );
			screen->publish( );
		} );
		event( "set", []( void* context, const char* const* arguments, std::size_t count ) {
			auto* screen = static_cast< SettingsScreen* >( context );
			if( count >= 2 )
				screen->m_model.set_value( argument_setting( arguments, count ), arguments[ 1 ] );
			screen->publish( );
		} );
		event( "step", []( void* context, const char* const* arguments, std::size_t count ) {
			auto* screen = static_cast< SettingsScreen* >( context );
			screen->m_model.step( argument_setting( arguments, count ), argument_steps( arguments, count, 1 ) );
			screen->publish( );
		} );
		event( "reset", []( void* context, const char* const* arguments, std::size_t count ) {
			auto* screen = static_cast< SettingsScreen* >( context );
			screen->m_model.reset( argument_setting( arguments, count ) );
			screen->publish( );
		} );
		// a key row binds on the rows that show it: the list's, or a page's
		// (a mod's keys on Mods, #1150).
		event( "capture", []( void* context, const char* const* arguments, std::size_t count ) {
			auto* screen = static_cast< SettingsScreen* >( context );
			screen->shown_model( ).begin_capture( argument_setting( arguments, count ) );
			screen->publish( );
		} );
		event( "clear", []( void* context, const char* const* arguments, std::size_t count ) {
			auto* screen = static_cast< SettingsScreen* >( context );
			screen->shown_model( ).clear_key( argument_setting( arguments, count ) );
			screen->publish( );
		} );
		// the capture's key, mouse button or wheel notch (ui_capture), and
		// its Cancel.
		event( "captured", []( void* context, const char* const* arguments, std::size_t count ) {
			auto* screen = static_cast< SettingsScreen* >( context );
			if( SettingsModel& model = screen->shown_model( ); model.capturing( ) ) {
				model.capture_key( key_from_capture( arguments, count ) );
				screen->publish( );
			}
		} );
		event( "cancel", []( void* context, const char* const*, std::size_t ) {
			auto* screen = static_cast< SettingsScreen* >( context );
			screen->shown_model( ).cancel_capture( );
			screen->publish( );
		} );
		// Escape clears a search, or else leaves the screen; a capture takes
		// its keys before they get here.
		event( "key", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t key{ };
			std::int32_t shift{ };
			argument_number( arguments, count, shift, 1 );
			if( argument_number( arguments, count, key ) )
				static_cast< SettingsScreen* >( context )->key( key, shift != 0 );
		} );
		event( "field_key", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t key{ };
			if( argument_number( arguments, count, key ) )
				static_cast< SettingsScreen* >( context )->field_key( key );
		} );
		// a press on a row: the keyboard's row, and the right button's menu.
		event( "row_press", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t setting{ -1 };
			std::int32_t button{ -1 };
			if( argument_number( arguments, count, setting ) && setting >= 0 &&
			    argument_number( arguments, count, button, 1 ) )
				static_cast< SettingsScreen* >( context )->press_row( static_cast< setting_id_t >( setting ), button );
		} );
		event( "reset_section", []( void* context, const char* const* arguments, std::size_t count ) {
			auto*        screen = static_cast< SettingsScreen* >( context );
			std::int32_t heading{ -1 };
			if( argument_number( arguments, count, heading ) && heading >= 0 &&
			    screen->shown_model( ).reset_section( static_cast< std::size_t >( heading ) ) )
				screen->publish( );
		} );
		event( "close", []( void* context, const char* const*, std::size_t ) {
			static_cast< SettingsScreen* >( context )->close( );
		} );
		event( "heading_button", []( void* context, const char* const* arguments, std::size_t count ) {
			auto* screen = static_cast< SettingsScreen* >( context );
			for( const heading_action_t& action : screen->m_heading_actions ) {
				if( count > 0 && action.m_open && std::strcmp( action.m_section, arguments[ 0 ] ) == 0 ) {
					action.m_open( action.m_context );
					return;
				}
			}
		} );

		// changes made elsewhere (a mod, a console command) show up too.
		m_listening = m_config.add_listener( &on_config_changed, this );

		bound = bound && m_ui.add_screen( screen_id, document );
		publish( );

		return bound;
	}

	bool SettingsScreen::set_heading_button( const char* section, const char* label, open_fn_t open, void* context ) {
		if( !section || !section[ 0 ] )
			return false;

		heading_action_t* slot{ };
		for( heading_action_t& action : m_heading_actions ) {
			if( action.m_open && std::strcmp( action.m_section, section ) == 0 ) {
				slot = &action;
				break;
			}
			if( !action.m_open && !slot )
				slot = &action;
		}
		if( !slot || !m_model.set_heading_button( section, open ? label : "" ) ||
		    !m_page_model.set_heading_button( section, open ? label : "" ) )
			return false;

		copy_text( slot->m_section, section );
		slot->m_open    = open;
		slot->m_context = context;
		if( m_handle != invalid_model )
			publish( );
		return true;
	}

	bool SettingsScreen::set_row_tool( const row_tool_t& tool ) {
		if( !m_model.set_row_tool( tool ) || !m_page_model.set_row_tool( tool ) )
			return false;
		if( m_handle != invalid_model )
			publish( );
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

	bool SettingsScreen::set_heading_image( const char* section, const char* source ) {
		if( !m_model.set_heading_image( section, source ) || !m_page_model.set_heading_image( section, source ) )
			return false;
		if( m_handle != invalid_model )
			publish( );
		return true;
	}

	bool SettingsScreen::open( ) {
		m_search.clear( );
		m_highlight = -1;
		m_stale     = false;
		m_model.set_focus( m_model.focused( ), false );
		m_model.rebuild( );
		publish( );

		return m_ui.open( screen_id );
	}

	void SettingsScreen::close( ) {
		end_search( );
		m_model.cancel_capture( );
		if( m_page_model.capturing( ) )
			m_page_model.cancel_capture( );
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

	void SettingsScreen::edit_values( setting_id_t setting, bind_kind_t kind ) {
		const setting_info_t* info = m_config.info( setting );
		if( info && ( m_model.offers( setting ) & row_offer::value_bind ) )
			m_values.open( { info->m_name, info->m_label, info->m_minimum, info->m_maximum,
			                 shown_model( ).stored( setting ), info->m_type == setting_type_t::integer },
			               kind );
	}

	bool SettingsScreen::press_value( bind_kind_t kind, const value_pair_t& pair, bool pressed ) {
		const setting_id_t id = m_config.find( pair.m_name.c_str( ) );
		double             value{ };
		if( id == invalid_setting || !( m_model.offers( id ) & row_offer::value_bind ) )
			return false;
		if( !settings::press_value( kind, pair, shown_model( ).stored( id ), pressed, value ) )
			return true;

		const bool done = m_model.set_value( id, value_text( value ).c_str( ) );
		if( done && m_handle != invalid_model && m_ui.showing( screen_id ) )
			publish( );
		return done;
	}

	bool SettingsScreen::toggle( const char* setting ) {
		const setting_id_t id   = setting ? m_config.find( setting ) : invalid_setting;
		const bool         done = id != invalid_setting && ( m_model.offers( id ) & row_offer::toggle_bind ) &&
		                  m_model.toggle( id );
		if( done && m_handle != invalid_model && m_ui.showing( screen_id ) )
			publish( );
		return done;
	}
}

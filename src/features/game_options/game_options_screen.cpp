#include "game_options_screen.h"

#include "display.h"
#include "number_steps.h"
#include "remembered_cvar.h"
#include "screen_input.h"
#include "settings/setting_binds.h"
#include "settings/settings_keys.h"
#include "text.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace p2sr::game_options {
	namespace {
		// the row fields RML binds: {{ row.label }}, row.on and so on.
		const ui_field_t row_fields[]{
		    { "id", ui_value_t::integer, offsetof( option_row_t, m_id ), 0 },
		    { "page", ui_value_t::integer, offsetof( option_row_t, m_page ), 0 },
		    { "section", ui_value_t::integer, offsetof( option_row_t, m_section ), 0 },
		    { "kind", ui_value_t::integer, offsetof( option_row_t, m_kind ), 0 },
		    { "heading", ui_value_t::toggle, offsetof( option_row_t, m_heading ), 0 },
		    { "client", ui_value_t::toggle, offsetof( option_row_t, m_client ), 0 },
		    { "seg", ui_value_t::integer, offsetof( option_row_t, m_seg ), 0 },
		    { "on", ui_value_t::toggle, offsetof( option_row_t, m_on ), 0 },
		    { "capturing", ui_value_t::toggle, offsetof( option_row_t, m_capturing ), 0 },
		    { "owned", ui_value_t::toggle, offsetof( option_row_t, m_owned ), 0 },
		    { "conflict", ui_value_t::toggle, offsetof( option_row_t, m_conflict ), 0 },
		    { "disabled", ui_value_t::toggle, offsetof( option_row_t, m_disabled ), 0 },
		    { "resettable", ui_value_t::toggle, offsetof( option_row_t, m_resettable ), 0 },
		    { "at_default", ui_value_t::toggle, offsetof( option_row_t, m_at_default ), 0 },
		    { "number", ui_value_t::decimal, offsetof( option_row_t, m_number ), 0 },
		    { "minimum", ui_value_t::decimal, offsetof( option_row_t, m_minimum ), 0 },
		    { "maximum", ui_value_t::decimal, offsetof( option_row_t, m_maximum ), 0 },
		    { "label", ui_value_t::text, offsetof( option_row_t, m_label ), sizeof( option_row_t::m_label ) },
		    { "description", ui_value_t::text, offsetof( option_row_t, m_description ), sizeof( option_row_t::m_description ) },
		    { "value", ui_value_t::text, offsetof( option_row_t, m_value ), sizeof( option_row_t::m_value ) },
		    { "range", ui_value_t::text, offsetof( option_row_t, m_range ), sizeof( option_row_t::m_range ) },
		    { "note", ui_value_t::text, offsetof( option_row_t, m_note ), sizeof( option_row_t::m_note ) },
		    { "key_count", ui_value_t::integer, offsetof( option_row_t, m_key_count ), 0 },
		    { "other_count", ui_value_t::integer, offsetof( option_row_t, m_other_count ), 0 },
		    { "place", ui_value_t::integer, offsetof( option_row_t, m_place ), 0 },
		    { "placing", ui_value_t::toggle, offsetof( option_row_t, m_placing ), 0 },
		    { "tag", ui_value_t::text, offsetof( option_row_t, m_tag ), sizeof( option_row_t::m_tag ) },
		    { "other0", ui_value_t::text, offsetof( option_row_t, m_others ) + 0 * sizeof( option_row_t::m_others[ 0 ] ), sizeof( option_row_t::m_others[ 0 ] ) },
		    { "other1", ui_value_t::text, offsetof( option_row_t, m_others ) + 1 * sizeof( option_row_t::m_others[ 0 ] ), sizeof( option_row_t::m_others[ 0 ] ) },
		    { "other2", ui_value_t::text, offsetof( option_row_t, m_others ) + 2 * sizeof( option_row_t::m_others[ 0 ] ), sizeof( option_row_t::m_others[ 0 ] ) },
		    { "code0", ui_value_t::integer, offsetof( option_row_t, m_key_codes ) + 0 * sizeof( std::int32_t ), 0 },
		    { "code1", ui_value_t::integer, offsetof( option_row_t, m_key_codes ) + 1 * sizeof( std::int32_t ), 0 },
		    { "code2", ui_value_t::integer, offsetof( option_row_t, m_key_codes ) + 2 * sizeof( std::int32_t ), 0 },
		    { "code3", ui_value_t::integer, offsetof( option_row_t, m_key_codes ) + 3 * sizeof( std::int32_t ), 0 },
		    { "key0", ui_value_t::text, offsetof( option_row_t, m_key_names ) + 0 * sizeof( option_row_t::m_key_names[ 0 ] ), sizeof( option_row_t::m_key_names[ 0 ] ) },
		    { "key1", ui_value_t::text, offsetof( option_row_t, m_key_names ) + 1 * sizeof( option_row_t::m_key_names[ 0 ] ), sizeof( option_row_t::m_key_names[ 0 ] ) },
		    { "key2", ui_value_t::text, offsetof( option_row_t, m_key_names ) + 2 * sizeof( option_row_t::m_key_names[ 0 ] ), sizeof( option_row_t::m_key_names[ 0 ] ) },
		    { "key3", ui_value_t::text, offsetof( option_row_t, m_key_names ) + 3 * sizeof( option_row_t::m_key_names[ 0 ] ), sizeof( option_row_t::m_key_names[ 0 ] ) },
		};
		static_assert( row_keys == 4 && row_others == 3, "one code and key field per shown key, one field per other command" );

		const ui_field_t section_fields[]{
		    { "index", ui_value_t::integer, offsetof( option_section_t, m_index ), 0 },
		    { "page", ui_value_t::integer, offsetof( option_section_t, m_page ), 0 },
		    { "label", ui_value_t::text, offsetof( option_section_t, m_label ), sizeof( option_section_t::m_label ) },
		};

		// the option an event names; option_count( ) for none.
		std::size_t argument_option( const char* const* arguments, std::size_t count ) {
			std::int32_t id{ };
			return argument_number( arguments, count, id ) && id >= 0 ? static_cast< std::size_t >( id ) : GameOptionsModel::option_count( );
		}

		GameOptionsScreen& screen_of( void* context ) {
			return *static_cast< GameOptionsScreen* >( context );
		}

		// a client row's setting (GameOptionsModel::client_setting): none for -1.
		setting_id_t setting_of( std::int32_t id ) noexcept {
			return id < 0 ? invalid_setting : static_cast< setting_id_t >( id );
		}

		// whether a list differs from the copy last shown, which it then
		// becomes.
		template < typename entry_t >
		bool changed( std::vector< entry_t >& shown, const entry_t* now, std::size_t count ) {
			if( shown.size( ) == count && std::memcmp( shown.data( ), now, count * sizeof( entry_t ) ) == 0 )
				return false;

			shown.assign( now, now + count );
			return true;
		}
	}

	GameOptionsScreen::~GameOptionsScreen( ) {
		remove( );
	}

	bool GameOptionsScreen::install( const sources_t& sources, Ui& ui, settings::SettingsScreen& settings ) {
		if( m_handle != invalid_model )
			return true;

		m_model.set_sources( sources );
		m_handle = ui.create_model( "game_options" );
		if( m_handle == invalid_model )
			return false;

		m_ui       = &ui;
		m_settings = &settings;
		// an option's values by place opened, closed or changed (#1269).
		settings.places( ).set_changed(
		    []( void* context ) {
			    screen_of( context ).publish_places( );
		    },
		    this );
		m_shown_rows.reserve( GameOptionsModel::max_rows );
		m_shown_sections.reserve( GameOptionsModel::max_sections );

		// the client's rows on these pages (#1064) are Settings' own: the
		// model keeps their places, Settings shows them, and a press on one
		// moves the keyboard's focus there.
		m_model.set_client_rows(
		    []( void* context, page_t page, settings::search_add_fn_t add, void* sink ) {
			    screen_of( context ).m_settings->page_entries( page_ids[ static_cast< std::size_t >( page ) ], add, sink );
		    },
		    this );
		settings.set_page_press(
		    []( void* context, setting_id_t setting ) {
			    screen_of( context ).press_client( setting );
		    },
		    this );

		// a choice row's dropdown picks and steps through the model, as the
		// rows' other controls do.
		Dropdown::source_t dropdown{ };
		dropdown.m_fill = []( void* context, std::int32_t owner, Dropdown& list ) {
			const GameOptionsModel& model   = screen_of( context ).m_model;
			const auto              option  = static_cast< std::size_t >( owner );
			const std::size_t       count   = model.choice_count( option );
			const std::size_t       current = model.current_choice( option );
			char                    label[ 64 ];
			for( std::size_t index = 0; index < count && model.choice_label( option, index, label, sizeof( label ) ); ++index )
				list.add( label, index == current );
			return count > 0;
		};
		dropdown.m_pick = []( void* context, std::int32_t owner, std::size_t index ) {
			GameOptionsScreen& screen = screen_of( context );
			screen.m_model.choose( static_cast< std::size_t >( owner ), index );
			screen.publish( );
		};
		dropdown.m_step = []( void* context, std::int32_t owner, std::int32_t direction ) {
			GameOptionsScreen& screen = screen_of( context );
			screen.m_model.step( static_cast< std::size_t >( owner ), direction );
			screen.publish( );
		};
		dropdown.m_context = this;

		bool bound = ui.bind_list( m_handle, "rows", row_fields, sizeof( row_fields ) / sizeof( row_fields[ 0 ] ), m_model.rows( ), sizeof( option_row_t ), m_model.row_count( ) ) &&
		             ui.bind_list( m_handle, "sections", section_fields, sizeof( section_fields ) / sizeof( section_fields[ 0 ] ), m_model.sections( ), sizeof( option_section_t ),
		                           m_model.section_count( ) ) &&
		             ui.bind_toggle( m_handle, "capturing", &m_capturing ) &&
		             ui.bind_integer( m_handle, "highlight", &m_highlight ) && ui.bind_integer( m_handle, "focus", &m_focus ) &&
		             ui.bind_toggle( m_handle, "focus_shown", &m_focus_shown ) && ui.bind_toggle( m_handle, "undo_shown", &m_undo_shown ) &&
		             ui.bind_toggle( m_handle, "undo_flip", &m_undo_flip ) && ui.bind_text( m_handle, "undo_text", m_undo_text, sizeof( m_undo_text ) ) &&
		             ui.bind_toggle( m_handle, "trial_shown", &m_trial_shown ) && ui.bind_toggle( m_handle, "trial_flip", &m_trial_flip ) &&
		             m_dropdown.bind( ui, m_handle, dropdown ) && m_values.bind( ui, m_handle );
		m_values.set_capture( member_callback< &GameOptionsScreen::capture_setting_bind >, this );

		// each event edits the model, then the page shows the result.
		const auto event = [ this, &ui, &bound ]( const char* name, ui_event_fn_t callback ) {
			bound = bound && ui.bind_event( m_handle, name, callback, this );
		};
		event( "opened", []( void* context, const char* const*, std::size_t ) {
			screen_of( context ).opened( );
		} );
		// picking a sub-section ends a search, as on the settings list.
		event( "section", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t section{ };
			if( argument_number( arguments, count, section ) )
				screen_of( context ).select_section( section );
		} );
		event( "toggle", []( void* context, const char* const* arguments, std::size_t count ) {
			GameOptionsScreen& screen = screen_of( context );
			screen.m_model.toggle( argument_option( arguments, count ) );
			screen.publish( );
		} );
		event( "step", []( void* context, const char* const* arguments, std::size_t count ) {
			GameOptionsScreen& screen = screen_of( context );
			screen.m_model.step( argument_option( arguments, count ), argument_steps( arguments, count, 1 ) );
			screen.publish( );
		} );
		event( "set", []( void* context, const char* const* arguments, std::size_t count ) {
			GameOptionsScreen& screen = screen_of( context );
			if( count >= 2 )
				screen.m_model.set_value( argument_option( arguments, count ), arguments[ 1 ] );
			screen.publish( );
		} );
		event( "capture", []( void* context, const char* const* arguments, std::size_t count ) {
			GameOptionsScreen& screen = screen_of( context );
			screen.m_model.begin_capture( argument_option( arguments, count ) );
			screen.publish( );
		} );
		event( "clear", []( void* context, const char* const* arguments, std::size_t count ) {
			GameOptionsScreen& screen = screen_of( context );
			screen.m_model.clear_key( argument_option( arguments, count ) );
			screen.publish( );
		} );
		// a Your keys entry's row or custom action (#1270).
		event( "go_to", []( void* context, const char* const* arguments, std::size_t count ) {
			screen_of( context ).go_to( argument_option( arguments, count ) );
		} );
		// a row back to its default, and the page's Restore defaults (#873).
		event( "reset", []( void* context, const char* const* arguments, std::size_t count ) {
			GameOptionsScreen& screen = screen_of( context );
			screen.m_model.reset( argument_option( arguments, count ) );
			screen.publish( );
		} );
		event( "restore", []( void* context, const char* const*, std::size_t ) {
			GameOptionsScreen& screen = screen_of( context );
			screen.m_model.restore_defaults( static_cast< page_t >( screen.m_page ) );
			screen.publish( );
		} );
		// the undo bar: Undo, and its time running out.
		event( "undo", []( void* context, const char* const*, std::size_t ) {
			GameOptionsScreen& screen = screen_of( context );
			screen.m_model.undo( );
			screen.publish( );
		} );
		event( "undo_over", []( void* context, const char* const*, std::size_t ) {
			GameOptionsScreen& screen = screen_of( context );
			screen.m_model.forget_undo( );
			screen.publish( );
		} );
		// a new video mode's trial: Keep, Revert, and its time running out.
		event( "keep", []( void* context, const char* const*, std::size_t ) {
			GameOptionsScreen& screen = screen_of( context );
			screen.m_model.keep_video( );
			screen.publish( );
		} );
		event( "revert", []( void* context, const char* const*, std::size_t ) {
			GameOptionsScreen& screen = screen_of( context );
			screen.m_model.revert_video( );
			screen.publish( );
		} );
		// an option's tag opens its values by place under it (#1269).
		event( "places", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t id{ -1 };
			if( argument_number( arguments, count, id ) && id >= 0 )
				screen_of( context ).open_places( id );
		} );
		// a press on a row moves the keyboard's focus there, without its ring;
		// the right button opens a number's Key & conditions.
		event( "press_row", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t id{ -1 };
			std::int32_t button{ -1 };
			if( argument_number( arguments, count, id ) && id >= 0 && argument_number( arguments, count, button, 1 ) )
				screen_of( context ).press_row( id, button );
		} );
		// a text field took or lost the focus.
		event( "editing", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t on{ };
			screen_of( context ).m_editing = argument_number( arguments, count, on ) && on != 0;
		} );
		event( "remove", []( void* context, const char* const* arguments, std::size_t count ) {
			GameOptionsScreen& screen = screen_of( context );
			std::int32_t       code{ };
			if( argument_number( arguments, count, code, 1 ) )
				screen.m_model.remove_key( argument_option( arguments, count ), code );
			screen.publish( );
		} );
		// what else a row's keys do (#710): one of them off its key.
		event( "remove_other", []( void* context, const char* const* arguments, std::size_t count ) {
			GameOptionsScreen& screen = screen_of( context );
			std::int32_t       index{ };
			if( argument_number( arguments, count, index, 1 ) && index >= 0 )
				screen.m_model.remove_other( argument_option( arguments, count ), static_cast< std::size_t >( index ) );
			screen.publish( );
		} );
		// the capture's key, mouse button or wheel notch (ui_capture), and
		// its Cancel.
		event( "captured", []( void* context, const char* const* arguments, std::size_t count ) {
			GameOptionsScreen& screen = screen_of( context );
			if( screen.m_model.capturing( ) ) {
				screen.m_model.capture_key( settings::key_from_capture( arguments, count ) );
				screen.publish( );
			}
		} );
		event( "cancel", []( void* context, const char* const*, std::size_t ) {
			GameOptionsScreen& screen = screen_of( context );
			screen.m_model.cancel_capture( );
			screen.publish( );
		} );
		// the keyboard (#873); a capture takes its keys before they get here.
		event( "key", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t key{ };
			std::int32_t shift{ };
			std::int32_t control{ };
			argument_number( arguments, count, shift, 1 );
			argument_number( arguments, count, control, 2 );
			if( argument_number( arguments, count, key ) )
				screen_of( context ).key( key, shift != 0, control != 0 );
		} );
		event( "close", []( void* context, const char* const*, std::size_t ) {
			screen_of( context ).close( );
		} );

		// the pages sit in Settings' navigation, which the document shows too.
		bound = bound && settings.bind_navigation( m_handle ) && settings.bind_search( m_handle );
		for( std::size_t page = 0; page < page_count; ++page )
			bound = bound && ui.add_screen( screen_ids[ page ], document ) && settings.add_page( page_ids[ page ], titles[ page ], screen_ids[ page ] );

		// every page's rows in Settings' search (#610).
		settings::search_source_t search{ };
		search.m_entries = []( void* context, settings::search_add_fn_t add, void* sink ) {
			const search_page_t& page = *static_cast< search_page_t* >( context );
			page.m_screen->search_entries( page.m_page, add, sink );
		};
		search.m_show = []( void* context, std::int32_t section, std::int32_t option ) {
			const search_page_t& page = *static_cast< search_page_t* >( context );
			return page.m_screen->reveal( page.m_page, section, option );
		};
		for( std::size_t page = 0; page < page_count; ++page ) {
			m_search_pages[ page ] = { this, static_cast< page_t >( page ) };
			search.m_context       = &m_search_pages[ page ];
			bound                  = bound && settings.add_search_source( page_ids[ page ], search );
		}

		// the display's sizes, now at the game's start: listing them takes
		// 15 to 35 ms on Windows (#946).
		read_display_sizes( );
		publish( );

		return bound;
	}

	void GameOptionsScreen::fill( ) {
		if( m_handle == invalid_model )
			return;

		read_display_sizes( );
		m_model.refresh( );
		show_client_rows( );
		publish( );
	}

	void GameOptionsScreen::show_client_rows( ) {
		std::size_t count{ };
		const auto* slots = m_model.client_slots( static_cast< page_t >( m_page ), count );
		m_settings->show_page_rows( page_ids[ static_cast< std::size_t >( m_page ) ], slots, count );
	}

	void GameOptionsScreen::remove( ) {
		if( m_handle == invalid_model )
			return;

		m_model.cancel_capture( );
		m_dropdown.close( );
		m_settings->places( ).set_changed( nullptr, nullptr );
		m_settings->set_page_press( nullptr, nullptr );
		m_settings->unbind_navigation( m_handle );
		for( const char* screen : screen_ids )
			m_ui->close( screen );
		m_ui->destroy_model( m_handle );
		m_handle = invalid_model;
	}

	void GameOptionsScreen::publish( ) {
		if( m_handle == invalid_model )
			return;

		prepare( );
		changed( m_shown_rows, m_model.rows( ), *m_model.row_count( ) );
		changed( m_shown_sections, m_model.sections( ), *m_model.section_count( ) );
		m_ui->dirty_all( m_handle );
	}

	// a page opened (#941): only what opening one changes is shown again,
	// and the rows and sub-sections only when reading the values again
	// changed them. Every page's document shares the model, so making it
	// all dirty read every row of all three documents again, about 15 ms.
	void GameOptionsScreen::publish_opened( ) {
		if( m_handle == invalid_model )
			return;

		prepare( );
		for( const char* name : { "capturing", "highlight", "focus", "focus_shown", "undo_shown", "undo_flip", "undo_text", "trial_shown", "trial_flip" } )
			m_ui->dirty( m_handle, name );
		if( changed( m_shown_rows, m_model.rows( ), *m_model.row_count( ) ) )
			m_ui->dirty( m_handle, "rows" );
		if( changed( m_shown_sections, m_model.sections( ), *m_model.section_count( ) ) )
			m_ui->dirty( m_handle, "sections" );
	}

	void GameOptionsScreen::prepare( ) {
		// each page's sub-sections, for Page Up from the page after it, and
		// the highlight on one the page has. Only once the page shows: one
		// still opening (open, reveal) is m_page only from opened( ), and
		// the page before it has fewer sections, which kept the highlight
		// on that page's last ("Portal gun") for Controls' later ones.
		for( std::size_t page = 0; page < page_count; ++page )
			m_settings->set_page_sections( page_ids[ page ], sections_of( static_cast< std::int32_t >( page ) ) );
		const std::int32_t sections = sections_of( m_page );
		if( sections > 0 && m_ui->showing( screen_ids[ static_cast< std::size_t >( m_page ) ] ) && m_settings->subsection( m_handle ) >= sections )
			m_settings->spy_subsection( m_handle, sections - 1 );

		// the client's rows show the page's focus and highlight (#1064).
		m_settings->focus_page_row( setting_of( m_model.client_setting( m_focus ) ), m_focus_shown );
		m_settings->highlight_page_row( setting_of( m_model.client_setting( m_highlight ) ) );

		// the options the client keeps in a setting of its own: their values
		// by place, and whether the editor is open under one.
		const std::int32_t placing = m_settings->places( ).owner( );
		for( std::size_t index = 0; index < *m_model.row_count( ); ++index ) {
			option_row_t& row = m_model.rows( )[ index ];
			row.m_place       = -1;
			row.m_placing     = false;
			row.m_tag[ 0 ]    = '\0';
			const char* name  = row.m_heading || row.m_client || row.m_id < 0 ? nullptr : m_model.name_of( static_cast< std::size_t >( row.m_id ) );
			for( const kept_option_t& kept : kept_options ) {
				if( !name || std::strcmp( name, kept.m_option->m_cvar ) != 0 )
					continue;
				const setting_id_t setting = m_settings->place_tag( kept.m_option->m_setting, row.m_tag, sizeof( row.m_tag ) );
				row.m_place                = setting == invalid_setting ? -1 : static_cast< std::int32_t >( setting );
				row.m_placing              = row.m_place >= 0 && row.m_place == placing;
			}
		}

		m_capturing   = m_model.capturing( );
		m_undo_shown  = m_model.can_undo( );
		m_trial_shown = m_model.video_trial( );
		if( m_undo_shown )
			copy_text( m_undo_text, m_model.undo_text( ) );
		// a new undoable edit, or a new mode on trial: its time starts over.
		if( m_undo_serial != m_model.undo_serial( ) ) {
			m_undo_serial = m_model.undo_serial( );
			m_undo_flip   = !m_undo_flip;
		}
		if( m_trial_serial != m_model.trial_serial( ) ) {
			m_trial_serial = m_model.trial_serial( );
			m_trial_flip   = !m_trial_flip;
		}
	}

	void GameOptionsScreen::publish_places( ) {
		if( m_handle == invalid_model )
			return;

		prepare( );
		if( changed( m_shown_rows, m_model.rows( ), *m_model.row_count( ) ) )
			m_ui->dirty( m_handle, "rows" );
	}

	void GameOptionsScreen::open_places( std::int32_t option ) {
		for( std::size_t index = 0; index < *m_model.row_count( ); ++index ) {
			const option_row_t& row = m_model.rows( )[ index ];
			if( row.m_heading || row.m_id != option || row.m_place < 0 )
				continue;

			// the whole list, the first place picked; a second click closes it.
			settings::PlaceEditor& places = m_settings->places( );
			if( places.owner( ) == row.m_place )
				places.close( );
			else if( !places.open( static_cast< setting_id_t >( row.m_place ), 0 ) )
				places.open( static_cast< setting_id_t >( row.m_place ), -1 );
			return;
		}
	}

	void GameOptionsScreen::key( std::int32_t key, bool shift, bool control ) {
		// a new video mode on trial: Enter keeps it, Escape goes back.
		if( m_model.video_trial( ) && ( key == ui_key::enter || key == ui_key::numpad_enter || key == ui_key::escape ) ) {
			if( key == ui_key::escape )
				m_model.revert_video( );
			else
				m_model.keep_video( );
			publish( );
			return;
		}

		if( key == ui_key::escape ) {
			if( m_model.capturing( ) ) {
				m_model.cancel_capture( );
				publish( );
			} else if( m_values.showing( ) ) {
				m_values.close( );
			} else if( m_settings->values( ).showing( ) ) {
				m_settings->values( ).close( );
			} else if( m_settings->places( ).showing( ) ) {
				m_settings->places( ).close( );
			} else if( m_settings->search( ).searching( ) ) {
				m_settings->end_search( );
			} else {
				close( );
			}
			return;
		}

		// a field's keys are its own, and the search lists its matches.
		if( m_editing || m_values.showing( ) || m_settings->values( ).showing( ) || m_settings->places( ).showing( ) || m_model.capturing( ) || m_settings->search( ).searching( ) )
			return;

		if( control ) {
			if( key == ui_key::z && m_model.undo( ) )
				publish( );
			return;
		}

		// the page is one list: the focus goes on through its sub-sections.
		// Up or Down first shows where it is after a click or a picked
		// sub-section, as on Settings' list.
		const auto move = [ this ]( std::int32_t direction ) {
			if( m_focus < 0 || m_focus_shown || ( direction != 1 && direction != -1 ) )
				m_focus = next_focus( m_model.rows( ), *m_model.row_count( ), m_page, -1, m_focus, direction );
			m_focus_shown = true;
			m_highlight   = -1;
			publish( );
		};
		switch( key ) {
		case ui_key::up:
			move( -1 );
			break;
		case ui_key::down:
			move( 1 );
			break;
		case ui_key::home:
			move( focus_first );
			break;
		case ui_key::end:
			move( focus_last );
			break;
		case ui_key::left:
		case ui_key::right:
			change( key == ui_key::left ? -1 : 1, shift );
			break;
		case ui_key::enter:
		case ui_key::numpad_enter:
		case ui_key::space:
			activate( shift );
			break;
		case ui_key::del:
			if( client_key( key, shift ) )
				break;
			if( m_focus >= 0 && !m_model.clear_key( static_cast< std::size_t >( m_focus ) ) )
				m_model.reset( static_cast< std::size_t >( m_focus ) );
			publish( );
			break;
		case ui_key::page_up:
			turn( -1 );
			break;
		case ui_key::page_down:
			turn( 1 );
			break;
		default:
			break;
		}
	}

	// the focused row's value: a switch off (Left) or on (Right), a number
	// or a list a step down or up (a number ten with Shift).
	void GameOptionsScreen::change( std::int32_t direction, bool shift ) {
		if( m_focus < 0 || client_key( direction < 0 ? ui_key::left : ui_key::right, shift ) )
			return;

		const auto option = static_cast< std::size_t >( m_focus );
		for( std::size_t index = 0; index < *m_model.row_count( ); ++index ) {
			const option_row_t& row = m_model.rows( )[ index ];
			if( row.m_heading || row.m_id != m_focus )
				continue;

			if( row.m_kind == static_cast< std::int32_t >( option_kind_t::number ) )
				m_model.step( option, direction * ( shift ? large_steps : 1.0 ) );
			else if( row.m_kind == static_cast< std::int32_t >( option_kind_t::choice ) )
				m_model.step( option, direction );
			else if( row.m_on != ( direction > 0 ) )
				m_model.toggle( option );
			m_focus_shown = true;
			publish( );
			return;
		}
	}

	void GameOptionsScreen::press_row( std::int32_t option, std::int32_t button ) {
		const bool moved = option != m_focus;
		if( moved ) {
			m_focus       = option;
			m_focus_shown = false;
		}
		if( settings::value_row_t values{ }; button == 1 && m_model.value_row( static_cast< std::size_t >( option ), values ) )
			m_values.open( values );
		else if( !moved )
			return;
		publish( );
	}

	// Enter on the focused row: a switch flips, a list opens, a key row
	// waits for a key; Shift+Enter on a number opens Key & conditions.
	void GameOptionsScreen::activate( bool shift ) {
		if( m_focus < 0 || client_key( ui_key::enter, shift ) )
			return;

		const auto option = static_cast< std::size_t >( m_focus );
		for( std::size_t index = 0; index < *m_model.row_count( ); ++index ) {
			const option_row_t& row = m_model.rows( )[ index ];
			if( row.m_heading || row.m_id != m_focus )
				continue;

			switch( static_cast< option_kind_t >( row.m_kind ) ) {
			case option_kind_t::toggle:
				m_model.toggle( option );
				break;
			case option_kind_t::choice:
				m_dropdown.open( m_focus );
				break;
			case option_kind_t::key:
			case option_kind_t::bound:
				m_model.begin_capture( option );
				break;
			case option_kind_t::number:
				if( settings::value_row_t values{ }; shift && m_model.value_row( option, values ) )
					m_values.open( values );
				break;
			}
			m_focus_shown = true;
			publish( );
			return;
		}
	}

	bool GameOptionsScreen::client_key( std::int32_t key, bool shift ) {
		if( m_model.client_setting( m_focus ) < 0 )
			return false;

		// Settings acts on the row, which already has the focus.
		m_focus_shown = true;
		publish( );
		m_settings->page_row_key( key, shift );
		return true;
	}

	void GameOptionsScreen::press_client( setting_id_t setting ) {
		const std::int32_t option = m_model.client_option( static_cast< std::int32_t >( setting ) );
		if( option < 0 || option == m_focus )
			return;

		m_focus       = option;
		m_focus_shown = false;
		publish( );
	}

	std::int32_t GameOptionsScreen::sections_of( std::int32_t page ) const noexcept {
		std::int32_t sections{ };
		for( std::size_t index = 0; index < *m_model.section_count( ); ++index )
			sections += m_model.sections( )[ index ].m_page == page ? 1 : 0;
		return sections;
	}

	void GameOptionsScreen::turn( std::int32_t direction ) {
		// the next sub-section scrolls into view; past the page's ends the
		// next page from its first, or the previous from its last, and past
		// these pages' ends Settings' pages around them.
		std::int32_t page    = m_page;
		std::int32_t section = m_settings->subsection( m_handle ) + direction;
		const bool   turned  = section < 0 || section >= sections_of( page );
		if( turned ) {
			page += direction;
			if( page < 0 || page >= static_cast< std::int32_t >( page_count ) ) {
				m_settings->turn_from( page_ids[ m_page ], direction );
				return;
			}
			if( !open( static_cast< page_t >( page ) ) )
				return;

			section = direction > 0 ? 0 : sections_of( page ) - 1;
		}
		m_highlight = -1;
		m_settings->set_subsection( m_handle, section, -1, turned );
		m_focus       = next_focus( m_model.rows( ), *m_model.row_count( ), page, section, -1, focus_first );
		m_focus_shown = true;
		publish( );
	}

	bool GameOptionsScreen::select_section( std::int32_t section ) {
		if( m_handle == invalid_model || section < 0 )
			return false;

		// the keyboard goes on from the section's first row.
		m_highlight   = -1;
		m_focus       = next_focus( m_model.rows( ), *m_model.row_count( ), m_page, section, -1, focus_first );
		m_focus_shown = false;
		m_settings->set_subsection( m_handle, section );
		publish( );
		return true;
	}

	bool GameOptionsScreen::reveal( page_t page, std::int32_t section, std::int32_t option ) {
		if( !open( page ) || section < 0 )
			return false;

		// the page opens there, with the row in view.
		m_settings->set_subsection( m_handle, section, option, true );
		m_highlight = option;
		publish( );
		return true;
	}

	bool GameOptionsScreen::reveal_option( std::size_t option ) {
		for( std::size_t index = 0; index < *m_model.row_count( ); ++index ) {
			const option_row_t& row = m_model.rows( )[ index ];
			if( !row.m_heading && row.m_id == static_cast< std::int32_t >( option ) )
				return reveal( static_cast< page_t >( row.m_page ), row.m_section, row.m_id );
		}

		return false;
	}

	bool GameOptionsScreen::go_to( std::size_t option ) {
		const bound_key_t* key = m_model.bound_key( option );
		if( !key )
			return false;

		// the first job with something to open; a copy, as opening a page
		// reads the binds again.
		const auto first = std::find_if( key->m_jobs.begin( ), key->m_jobs.end( ), owned );
		if( first == key->m_jobs.end( ) )
			return false;

		const key_job_t job = *first;
		switch( job.m_source ) {
		case key_source_t::game:
			return !job.m_target.empty( ) && reveal_option( m_model.find( job.m_target.c_str( ) ) );

		case key_source_t::setting: {
			// a game option's own row (cl_fov), else the Settings row, on
			// one of these pages or on the list.
			const std::size_t own = m_model.find( job.m_target.c_str( ) );
			if( own < GameOptionsModel::option_count( ) )
				return reveal_option( own );

			const setting_id_t setting = m_owners.m_setting ? m_owners.m_setting( m_owners.m_context, job.m_target.c_str( ) ) : invalid_setting;
			if( setting == invalid_setting )
				return false;

			const std::int32_t client = m_model.client_option( static_cast< std::int32_t >( setting ) );
			return client >= 0 ? reveal_option( static_cast< std::size_t >( client ) ) : m_settings->reveal_setting( setting );
		}

		case key_source_t::action:
		case key_source_t::remap:
			return m_owners.m_action && m_owners.m_action( m_owners.m_context, job.m_action );
		}

		return false;
	}

	void GameOptionsScreen::search_entries( page_t page, settings::search_add_fn_t add, void* sink ) {
		if( *m_model.row_count( ) == 0 )
			m_model.refresh( );

		const option_row_t* rows = m_model.rows( );
		const char*         section{ };
		for( std::size_t index = 0; index < *m_model.row_count( ); ++index ) {
			const option_row_t& row = rows[ index ];
			if( row.m_page != static_cast< std::int32_t >( page ) )
				continue;

			if( row.m_heading )
				section = row.m_label;
			else
				add( sink, { row.m_label, row.m_description, section, m_model.name_of( static_cast< std::size_t >( row.m_id ) ), row.m_section, row.m_id } );
		}
	}

	void GameOptionsScreen::opened( ) {
		// every page is the same document: the one showing says which page
		// this is.
		for( std::size_t page = 0; page < page_count; ++page ) {
			if( m_ui->showing( screen_ids[ page ] ) && m_page != static_cast< std::int32_t >( page ) ) {
				m_page = static_cast< std::int32_t >( page );
				m_settings->turn_page( m_handle );
			}
		}
		m_model.cancel_capture( );
		m_model.forget_undo( );
		m_dropdown.close( );
		m_values.close( );
		m_editing = false;

		read_display_sizes( );
		m_model.refresh( );
		show_client_rows( );

		take_pending_bind( );
		publish_opened( );
	}

	// the display's sizes for Resolution, read once they are known: too slow
	// for a page switch on Windows (#941), and the game's own list doesn't
	// change either. On Linux they are known once the game's video started.
	void GameOptionsScreen::read_display_sizes( ) {
		if( m_model.has_display_sizes( ) )
			return;

		os::display_size_t sizes[ os::max_display_sizes ];
		m_model.set_display_sizes( sizes, os::display_sizes( sizes, os::max_display_sizes ) );
	}

	void GameOptionsScreen::take_pending_bind( ) {
		// the list glides down to the new row, as a section picked in the
		// navigation does, and the row keeps in view while it waits.
		if( m_pending_bind[ 0 ] && m_page == static_cast< std::int32_t >( page_t::controls ) ) {
			const std::size_t  bind    = m_model.add_setting_bind( m_pending_bind );
			const std::size_t  option  = bind != GameOptionsModel::no_option ? bind : m_model.find( m_pending_bind );
			const std::int32_t own     = key_section( option );
			const std::int32_t section = own >= 0 ? own : m_model.find_section( page_t::controls, GameOptionsModel::keys_section );
			if( option != GameOptionsModel::no_option && section >= 0 ) {
				m_highlight = -1;
				m_focus     = static_cast< std::int32_t >( option );
				m_settings->set_subsection( m_handle, section, m_focus );
				m_model.begin_capture( option );
			}
		}
		m_pending_bind[ 0 ] = '\0';
	}

	bool GameOptionsScreen::clear_setting_bind( const char* command ) {
		const bool done = m_model.clear_command( command );
		if( done )
			publish( );
		return done;
	}

	bool GameOptionsScreen::press_value( settings::bind_kind_t kind, const settings::value_pair_t& pair, bool pressed ) {
		const bool done = m_model.press_value( kind, pair, pressed );
		if( done )
			publish( );
		return done;
	}

	std::int32_t GameOptionsScreen::key_section( std::size_t option ) const {
		// a key of Controls' own (a viewsnap bind's row on Session settings, #1309): its row's sub-section.
		for( std::size_t index = 0; index < *m_model.row_count( ); ++index ) {
			const option_row_t& row = m_model.rows( )[ index ];
			if( !row.m_heading && row.m_page == static_cast< std::int32_t >( page_t::controls ) && row.m_id == static_cast< std::int32_t >( option ) &&
			    row.m_kind == static_cast< std::int32_t >( option_kind_t::key ) )
				return row.m_section;
		}
		return -1;
	}

	bool GameOptionsScreen::capture_setting_bind( const char* command ) {
		// a Settings row's bind, or a custom action's row (#1061), which may
		// be new since the rows were made.
		settings::bind_kind_t kind{ };
		std::string           setting;
		if( !settings::parse_setting_bind( command, kind, setting ) ) {
			m_model.refresh( );
			const std::size_t option = m_model.find( command );
			if( option < GameOptionsModel::custom_action_base && key_section( option ) < 0 )
				return false;
		}

		// set first: the page's opened event takes it, whenever it comes;
		// a Controls page that shows already takes it now.
		copy_text( m_pending_bind, command );
		if( m_ui && m_ui->showing( screen_ids[ static_cast< std::size_t >( page_t::controls ) ] ) && m_page == static_cast< std::int32_t >( page_t::controls ) ) {
			take_pending_bind( );
			publish( );
			return true;
		}
		if( open( page_t::controls ) )
			return true;

		m_pending_bind[ 0 ] = '\0';
		return false;
	}

	bool GameOptionsScreen::open( page_t page ) {
		const auto index = static_cast< std::size_t >( page );
		if( m_handle == invalid_model || index >= page_count )
			return false;

		// Settings closes the list and the other pages first; the page
		// starts at its top, as from the navigation.
		m_settings->close( );
		for( const char* screen : screen_ids )
			m_ui->close( screen );
		m_highlight = -1;
		m_focus     = -1;
		m_settings->set_subsection( m_handle, 0, -1, true );
		publish( );
		return m_ui->open( screen_ids[ index ] );
	}

	void GameOptionsScreen::close( ) {
		if( m_handle == invalid_model )
			return;

		// a video mode not kept goes back.
		m_model.revert_video( );
		m_model.cancel_capture( );
		m_dropdown.close( );
		m_settings->menu( ).close( );
		m_settings->dropdown( ).close( );
		m_settings->values( ).close( );
		m_settings->places( ).close( );
		m_settings->end_search( );
		for( const char* screen : screen_ids )
			m_ui->close( screen );
	}

	bool GameOptionsScreen::showing( ) const noexcept {
		for( const char* screen : screen_ids ) {
			if( m_ui && m_ui->showing( screen ) )
				return true;
		}

		return false;
	}

	void GameOptionsScreen::command( int count, const char* const* arguments, print_fn_t print, void* context ) {
		const auto line = [ print, context ]( const std::string& text ) {
			print( context, ( "[p2sr] game options: " + text ).c_str( ) );
		};
		const std::string verb = count >= 2 && arguments[ 1 ] ? arguments[ 1 ] : "";
		const auto        word = [ count, arguments ]( int index ) {
            return count > index && arguments[ index ] ? arguments[ index ] : "";
		};

		if( verb == "refresh" ) {
			m_model.refresh( );
			show_client_rows( );
			publish( );
			line( std::to_string( *m_model.row_count( ) ) + " rows" );
		} else if( verb == "check" ) {
			line( std::to_string( m_model.mismatches( ) ) + " values differ from the game's" );
		} else if( verb == "set" && count == 4 ) {
			const std::size_t option = m_model.find( word( 2 ) );
			const bool        done   = m_model.set_value( option, word( 3 ) );
			publish( );
			line( std::string( done ? "set " : "couldn't set " ) + word( 2 ) + " to " + word( 3 ) );
		} else if( verb == "bind" && count == 4 ) {
			// a Settings row's bind gets its row, as its menu's Bind does.
			std::size_t option = m_model.find( word( 2 ) );
			if( option == GameOptionsModel::option_count( ) )
				option = m_model.add_setting_bind( word( 2 ) );
			const bool done = m_model.begin_capture( option ) && m_model.capture_key( settings::key_named( word( 3 ) ) );
			m_model.cancel_capture( );
			publish( );
			line( std::string( done ? "bound " : "couldn't bind " ) + word( 3 ) + " to " + word( 2 ) );
		} else if( verb == "unbind" && count == 4 ) {
			const bool done = m_model.remove_key( m_model.find( word( 2 ) ), settings::key_named( word( 3 ) ) );
			publish( );
			line( std::string( done ? "unbound " : "couldn't unbind " ) + word( 3 ) + " from " + word( 2 ) );
		} else if( verb == "clear" && count == 3 ) {
			const bool done = m_model.clear_key( m_model.find( word( 2 ) ) );
			publish( );
			line( std::string( done ? "cleared " : "couldn't clear " ) + word( 2 ) );
		} else if( verb == "keys" && count == 3 ) {
			line( std::string( word( 2 ) ) + " is on: " + m_model.keys_of( word( 2 ) ) );
		} else {
			line( "usage: p2sr_options refresh | check | set <variable> <value> | bind <command> <key> | unbind <command> <key> | clear <command> | keys <command>" );
		}
	}
}

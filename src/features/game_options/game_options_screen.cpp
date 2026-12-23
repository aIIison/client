// the Video, Audio and Controls pages: their document's rows and events, what shows, and opening
// them.
#include "game_options_screen.h"

#include "display.h"
#include "remembered_cvar.h"
#include "screen_input.h"
#include "settings/setting_binds.h"
#include "settings/settings_keys.h"
#include "text.h"

#include <algorithm>
#include <cstdio>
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
		    { "description", ui_value_t::text, offsetof( option_row_t, m_description ),
		      sizeof( option_row_t::m_description ) },
		    { "value", ui_value_t::text, offsetof( option_row_t, m_value ), sizeof( option_row_t::m_value ) },
		    { "range", ui_value_t::text, offsetof( option_row_t, m_range ), sizeof( option_row_t::m_range ) },
		    { "note", ui_value_t::text, offsetof( option_row_t, m_note ), sizeof( option_row_t::m_note ) },
		    { "key_count", ui_value_t::integer, offsetof( option_row_t, m_key_count ), 0 },
		    { "other_count", ui_value_t::integer, offsetof( option_row_t, m_other_count ), 0 },
		    { "place", ui_value_t::integer, offsetof( option_row_t, m_place ), 0 },
		    { "placing", ui_value_t::toggle, offsetof( option_row_t, m_placing ), 0 },
		    { "tag", ui_value_t::text, offsetof( option_row_t, m_tag ), sizeof( option_row_t::m_tag ) },
		    { "other0", ui_value_t::text,
		      offsetof( option_row_t, m_others ) + 0 * sizeof( option_row_t::m_others[ 0 ] ),
		      sizeof( option_row_t::m_others[ 0 ] ) },
		    { "other1", ui_value_t::text,
		      offsetof( option_row_t, m_others ) + 1 * sizeof( option_row_t::m_others[ 0 ] ),
		      sizeof( option_row_t::m_others[ 0 ] ) },
		    { "other2", ui_value_t::text,
		      offsetof( option_row_t, m_others ) + 2 * sizeof( option_row_t::m_others[ 0 ] ),
		      sizeof( option_row_t::m_others[ 0 ] ) },
		    { "code0", ui_value_t::integer, offsetof( option_row_t, m_key_codes ) + 0 * sizeof( std::int32_t ), 0 },
		    { "code1", ui_value_t::integer, offsetof( option_row_t, m_key_codes ) + 1 * sizeof( std::int32_t ), 0 },
		    { "code2", ui_value_t::integer, offsetof( option_row_t, m_key_codes ) + 2 * sizeof( std::int32_t ), 0 },
		    { "code3", ui_value_t::integer, offsetof( option_row_t, m_key_codes ) + 3 * sizeof( std::int32_t ), 0 },
		    { "key0", ui_value_t::text,
		      offsetof( option_row_t, m_key_names ) + 0 * sizeof( option_row_t::m_key_names[ 0 ] ),
		      sizeof( option_row_t::m_key_names[ 0 ] ) },
		    { "key1", ui_value_t::text,
		      offsetof( option_row_t, m_key_names ) + 1 * sizeof( option_row_t::m_key_names[ 0 ] ),
		      sizeof( option_row_t::m_key_names[ 0 ] ) },
		    { "key2", ui_value_t::text,
		      offsetof( option_row_t, m_key_names ) + 2 * sizeof( option_row_t::m_key_names[ 0 ] ),
		      sizeof( option_row_t::m_key_names[ 0 ] ) },
		    { "key3", ui_value_t::text,
		      offsetof( option_row_t, m_key_names ) + 3 * sizeof( option_row_t::m_key_names[ 0 ] ),
		      sizeof( option_row_t::m_key_names[ 0 ] ) },
		};
		static_assert( row_keys == 4 && row_others == 3,
		               "one code and key field per shown key, one field per other command" );

		const ui_field_t section_fields[]{
		    { "index", ui_value_t::integer, offsetof( option_section_t, m_index ), 0 },
		    { "page", ui_value_t::integer, offsetof( option_section_t, m_page ), 0 },
		    { "label", ui_value_t::text, offsetof( option_section_t, m_label ), sizeof( option_section_t::m_label ) },
		};

		// a client row's setting (GameOptionsModel::client_setting): none for -1.
		setting_id_t setting_of( std::int32_t id ) noexcept {
			return id < 0 ? invalid_setting : static_cast< setting_id_t >( id );
		}

		// whether a list differs from the copy last shown, which it then becomes.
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

		// an option's values by place opened, closed or changed.
		settings.places( ).set_changed( member_callback< &GameOptionsScreen::publish_places >, this );

		m_shown_rows.reserve( GameOptionsModel::max_rows );
		m_shown_sections.reserve( GameOptionsModel::max_sections );

		// the client's rows on these pages are Settings' own: the model keeps their places, Settings shows
		// them, and a press on one moves the keyboard's focus there.
		m_model.set_client_rows( member_callback< &GameOptionsScreen::client_entries >, this );
		settings.set_page_press( member_callback< &GameOptionsScreen::press_client >, this );

		const bool bound = bind_model( ) && add_to_settings( );

		// the display's sizes, now at the game's start: listing them takes 15 to 35 ms on Windows.
		read_display_sizes( );
		publish( );

		return bound;
	}

	void GameOptionsScreen::client_entries( page_t page, settings::search_add_fn_t add, void* sink ) const {
		m_settings->page_entries( page_ids[ static_cast< std::size_t >( page ) ], add, sink );
	}

	// -- a choice's list --

	// a choice row's dropdown picks and steps through the model, as the rows' other controls do.
	Dropdown::source_t GameOptionsScreen::dropdown_source( ) {
		Dropdown::source_t dropdown{ };
		dropdown.m_fill    = member_callback< &GameOptionsScreen::fill_choices >;
		dropdown.m_pick    = member_callback< &GameOptionsScreen::on_choose >;
		dropdown.m_step    = member_callback< &GameOptionsScreen::on_direction >;
		dropdown.m_context = this;

		return dropdown;
	}

	bool GameOptionsScreen::fill_choices( std::int32_t owner, Dropdown& list ) {
		const auto        option  = static_cast< std::size_t >( owner );
		const std::size_t count   = m_model.choice_count( option );
		const std::size_t current = m_model.current_choice( option );

		char label[ 64 ];
		for( std::size_t index = 0; index < count; ++index ) {
			if( !m_model.choice_label( option, index, label, sizeof( label ) ) )
				break;

			list.add( label, index == current );
		}

		return count > 0;
	}

	void GameOptionsScreen::on_choose( std::int32_t owner, std::size_t index ) {
		m_model.choose( static_cast< std::size_t >( owner ), index );
		publish( );
	}

	void GameOptionsScreen::on_direction( std::int32_t owner, std::int32_t direction ) {
		on_step( static_cast< std::size_t >( owner ), direction );
	}

	// -- the document --

	bool GameOptionsScreen::bind_model( ) {
		Ui&            ui = *m_ui;
		model_binder_t bind{ ui, m_handle, this };

		// the rows, and where the keyboard is on them.
		bind.list( "rows", row_fields, m_model.rows( ), *m_model.row_count( ) );
		bind.list( "sections", section_fields, m_model.sections( ), *m_model.section_count( ) );
		bind.value( "capturing", m_capturing );
		bind.value( "highlight", m_highlight );
		bind.value( "focus", m_focus );
		bind.value( "focus_shown", m_focus_shown );

		// the undo bar and the video mode's trial.
		bind.value( "undo_shown", m_undo_shown );
		bind.value( "undo_flip", m_undo_flip );
		bind.value( "undo_text", m_undo_text );
		bind.value( "trial_shown", m_trial_shown );
		bind.value( "trial_flip", m_trial_flip );

		bind.also( m_dropdown.bind( ui, m_handle, dropdown_source( ) ) );
		bind.also( m_values.bind( ui, m_handle ) );
		m_values.set_capture( member_callback< &GameOptionsScreen::capture_setting_bind >, this );

		// each event edits the model, then the page shows the result.
		bind_value_events( bind );
		bind_page_events( bind );
		bind_key_events( bind );

		return bind.m_bound;
	}

	// -- a row's controls --

	void GameOptionsScreen::bind_value_events( model_binder_t& bind ) {
		bind.event< &GameOptionsScreen::opened >( "opened" );

		// picking a sub-section ends a search, as on the settings list.
		bind.event< &GameOptionsScreen::select_section >( "section" );
		bind.event< &GameOptionsScreen::on_toggle >( "toggle" );
		bind.event< &GameOptionsScreen::on_step >( "step" );
		bind.event< &GameOptionsScreen::on_set >( "set" );
		bind.event< &GameOptionsScreen::on_capture >( "capture" );
		bind.event< &GameOptionsScreen::on_clear >( "clear" );

		// a Your keys entry's row or custom action.
		bind.event< &GameOptionsScreen::go_to >( "go_to" );
	}

	void GameOptionsScreen::on_toggle( std::size_t option ) {
		m_model.toggle( option );
		publish( );
	}

	void GameOptionsScreen::on_step( std::size_t option, double steps ) {
		m_model.step( option, steps );
		publish( );
	}

	void GameOptionsScreen::on_set( std::size_t option, const char* text ) {
		m_model.set_value( option, text );
		publish( );
	}

	void GameOptionsScreen::on_capture( std::size_t option ) {
		m_model.begin_capture( option );
		publish( );
	}

	void GameOptionsScreen::on_clear( std::size_t option ) {
		m_model.clear_key( option );
		publish( );
	}

	// -- the page's bars --

	// back to the defaults, the undo bar, a new video mode's trial, and the focus.
	void GameOptionsScreen::bind_page_events( model_binder_t& bind ) {
		// a row back to its default, and the page's Restore defaults.
		bind.event< &GameOptionsScreen::on_reset >( "reset" );
		bind.event< &GameOptionsScreen::on_restore >( "restore" );

		// the undo bar: Undo, and its time running out.
		bind.event< &GameOptionsScreen::on_undo >( "undo" );
		bind.event< &GameOptionsScreen::on_undo_over >( "undo_over" );

		// a new video mode's trial: Keep, Revert, and its time running out.
		bind.event< &GameOptionsScreen::on_keep >( "keep" );
		bind.event< &GameOptionsScreen::on_revert >( "revert" );

		// an option's tag opens its values by place under it.
		bind.event< &GameOptionsScreen::open_places >( "places" );

		// a press on a row moves the keyboard's focus there, without its ring; the right button opens a
		// number's Key & conditions.
		bind.event< &GameOptionsScreen::on_press_row >( "press_row" );

		// a text field took or lost the focus.
		bind.event< &GameOptionsScreen::set_editing >( "editing" );
	}

	void GameOptionsScreen::on_reset( std::size_t option ) {
		m_model.reset( option );
		publish( );
	}

	void GameOptionsScreen::on_restore( ) {
		m_model.restore_defaults( static_cast< page_t >( m_page ) );
		publish( );
	}

	void GameOptionsScreen::on_undo( ) {
		m_model.undo( );
		publish( );
	}

	void GameOptionsScreen::on_undo_over( ) {
		m_model.forget_undo( );
		publish( );
	}

	void GameOptionsScreen::on_keep( ) {
		m_model.keep_video( );
		publish( );
	}

	void GameOptionsScreen::on_revert( ) {
		m_model.revert_video( );
		publish( );
	}

	void GameOptionsScreen::on_press_row( std::size_t option, std::int32_t button ) {
		press_row( static_cast< std::int32_t >( option ), button );
	}

	void GameOptionsScreen::set_editing( bool editing ) {
		m_editing = editing;
	}

	// -- a key row's keys --

	// a key row's keys, and the keyboard.
	void GameOptionsScreen::bind_key_events( model_binder_t& bind ) {
		bind.event< &GameOptionsScreen::on_remove >( "remove" );

		// what else a row's keys do: one of them off its key.
		bind.event< &GameOptionsScreen::on_remove_other >( "remove_other" );

		// the capture's key, mouse button or wheel notch (ui_capture), and its Cancel.
		bind.event( "captured", member_callback< &GameOptionsScreen::on_captured > );
		bind.event< &GameOptionsScreen::on_cancel >( "cancel" );

		// the keyboard; a capture takes its keys before they get here.
		bind.event< &GameOptionsScreen::key >( "key" );
		bind.event< &GameOptionsScreen::close >( "close" );
	}

	void GameOptionsScreen::on_remove( std::size_t option, std::int32_t code ) {
		m_model.remove_key( option, code );
		publish( );
	}

	void GameOptionsScreen::on_remove_other( std::size_t option, std::size_t index ) {
		m_model.remove_other( option, index );
		publish( );
	}

	void GameOptionsScreen::on_captured( const char* const* arguments, std::size_t count ) {
		if( !m_model.capturing( ) )
			return;

		m_model.capture_key( settings::key_from_capture( arguments, count ) );
		publish( );
	}

	void GameOptionsScreen::on_cancel( ) {
		m_model.cancel_capture( );
		publish( );
	}

	// -- in Settings --

	// the pages sit in Settings' navigation, which the document shows too, and
	// every page's rows in its search.
	bool GameOptionsScreen::add_to_settings( ) {
		if( !m_settings->bind_navigation( m_handle ) || !m_settings->bind_search( m_handle ) )
			return false;

		// a screen per page.
		for( std::size_t page = 0; page < page_count; ++page ) {
			if( !m_ui->add_screen( screen_ids[ page ], document ) ||
			    !m_settings->add_page( page_ids[ page ], titles[ page ], screen_ids[ page ] ) )
				return false;
		}

		// each page's rows in the search.
		settings::search_source_t search{ };
		search.m_entries = member_callback< &search_page_t::add_entries >;
		search.m_show    = member_callback< &search_page_t::reveal >;
		for( std::size_t page = 0; page < page_count; ++page ) {
			m_search_pages[ page ] = { this, static_cast< page_t >( page ) };
			search.m_context       = &m_search_pages[ page ];
			if( !m_settings->add_search_source( page_ids[ page ], search ) )
				return false;
		}

		return true;
	}

	// -- what shows --

	void GameOptionsScreen::fill( ) {
		if( m_handle == invalid_model )
			return;

		read_display_sizes( );
		m_model.refresh( );
		show_client_rows( );
		publish( );
	}

	void GameOptionsScreen::show_client_rows( ) {
		std::size_t                  count{ };
		const settings::page_slot_t* slots = m_model.client_slots( static_cast< page_t >( m_page ), count );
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

	// only what opening a page changes is shown again, and the rows and sub-sections only when reading
	// the values again changed them. every page's document shares the model, so making it all dirty
	// read every row of all three documents again, about 15 ms.
	void GameOptionsScreen::publish_opened( ) {
		if( m_handle == invalid_model )
			return;

		prepare( );
		constexpr const char* names[]{
		    "capturing", "highlight", "focus",       "focus_shown", "undo_shown",
		    "undo_flip", "undo_text", "trial_shown", "trial_flip",
		};
		for( const char* name : names )
			m_ui->dirty( m_handle, name );

		if( changed( m_shown_rows, m_model.rows( ), *m_model.row_count( ) ) )
			m_ui->dirty( m_handle, "rows" );
		if( changed( m_shown_sections, m_model.sections( ), *m_model.section_count( ) ) )
			m_ui->dirty( m_handle, "sections" );
	}

	void GameOptionsScreen::prepare( ) {
		prepare_sections( );

		// the client's rows show the page's focus and highlight.
		m_settings->focus_page_row( setting_of( m_model.client_setting( m_focus ) ), m_focus_shown );
		m_settings->highlight_page_row( setting_of( m_model.client_setting( m_highlight ) ) );

		prepare_places( );

		// the bars.
		m_capturing   = m_model.capturing( );
		m_undo_shown  = m_model.can_undo( );
		m_trial_shown = m_model.video_trial( );

		if( m_undo_shown )
			copy_text( m_undo_text, m_model.undo_text( ) );

		restart_countdowns( );
	}

	// each page's sub-sections, for Page Up from the page after it, and the highlight on one the page has.
	void GameOptionsScreen::prepare_sections( ) {
		for( std::size_t page = 0; page < page_count; ++page )
			m_settings->set_page_sections( page_ids[ page ], sections_of( static_cast< std::int32_t >( page ) ) );

		// only once the page shows: one still opening is m_page only from opened( ), and the page before it
		// may have fewer sections.
		const std::int32_t sections = sections_of( m_page );
		if( sections == 0 || !m_ui->showing( screen_ids[ static_cast< std::size_t >( m_page ) ] ) )
			return;

		if( m_settings->subsection( m_handle ) >= sections )
			m_settings->spy_subsection( m_handle, sections - 1 );
	}

	// the options the client keeps in a setting of its own: their values by place, and whether the editor is
	// open under one.
	void GameOptionsScreen::prepare_places( ) {
		const std::int32_t placing = m_settings->places( ).owner( );
		for( std::size_t index = 0; index < *m_model.row_count( ); ++index ) {
			option_row_t& row = m_model.rows( )[ index ];
			row.m_place       = -1;
			row.m_placing     = false;
			row.m_tag[ 0 ]    = '\0';
			if( row.m_heading || row.m_client || row.m_id < 0 )
				continue;

			const char* name = m_model.name_of( static_cast< std::size_t >( row.m_id ) );
			for( const kept_option_t& kept : kept_options ) {
				if( !name || std::strcmp( name, kept.m_option->m_cvar ) != 0 )
					continue;

				const char*        by_name = kept.m_option->m_setting;
				const setting_id_t setting = m_settings->place_tag( by_name, row.m_tag, sizeof( row.m_tag ) );
				row.m_place                = setting == invalid_setting ? -1 : static_cast< std::int32_t >( setting );
				row.m_placing              = row.m_place >= 0 && row.m_place == placing;
			}
		}
	}

	// a new undoable edit, or a new mode on trial: its time starts over.
	void GameOptionsScreen::restart_countdowns( ) {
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
		const option_row_t* row = row_of( option );
		if( !row || row->m_place < 0 )
			return;

		// the whole list, the first place picked; a second click closes it.
		settings::PlaceEditor& places  = m_settings->places( );
		const auto             setting = static_cast< setting_id_t >( row->m_place );
		if( places.owner( ) == row->m_place )
			places.close( );
		else if( !places.open( setting, 0 ) )
			places.open( setting, -1 );
	}

	// -- going to a row --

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

	const option_row_t* GameOptionsScreen::row_of( std::int32_t option ) const noexcept {
		for( std::size_t index = 0; index < *m_model.row_count( ); ++index ) {
			const option_row_t& row = m_model.rows( )[ index ];
			if( !row.m_heading && row.m_id == option )
				return &row;
		}

		return nullptr;
	}

	bool GameOptionsScreen::reveal_option( std::size_t option ) {
		const option_row_t* row = row_of( static_cast< std::int32_t >( option ) );
		return row && reveal( static_cast< page_t >( row->m_page ), row->m_section, row->m_id );
	}

	bool GameOptionsScreen::go_to( std::size_t option ) {
		const bound_key_t* key = m_model.bound_key( option );
		if( !key )
			return false;

		// the first job with something to open; a copy, as opening a page reads the binds again.
		const auto first = std::find_if( key->m_jobs.begin( ), key->m_jobs.end( ), owned );
		if( first == key->m_jobs.end( ) )
			return false;

		const key_job_t job = *first;
		switch( job.m_source ) {
		case key_source_t::game:
			return !job.m_target.empty( ) && reveal_option( m_model.find( job.m_target.c_str( ) ) );

		case key_source_t::setting:
			return go_to_setting( job.m_target );

		case key_source_t::action:
		case key_source_t::remap:
			return m_owners.m_action && m_owners.m_action( m_owners.m_context, job.m_action );
		}

		return false;
	}

	// a game option's own row (cl_fov), else the Settings row, on one of these pages or on the list.
	bool GameOptionsScreen::go_to_setting( const std::string& name ) {
		const std::size_t own = m_model.find( name.c_str( ) );
		if( own < GameOptionsModel::option_count( ) )
			return reveal_option( own );

		if( !m_owners.m_setting )
			return false;

		const setting_id_t setting = m_owners.m_setting( m_owners.m_context, name.c_str( ) );
		if( setting == invalid_setting )
			return false;

		const std::int32_t client = m_model.client_option( static_cast< std::int32_t >( setting ) );
		if( client >= 0 )
			return reveal_option( static_cast< std::size_t >( client ) );

		return m_settings->reveal_setting( setting );
	}

	void GameOptionsScreen::search_entries( page_t page, settings::search_add_fn_t add, void* sink ) {
		if( *m_model.row_count( ) == 0 )
			m_model.refresh( );

		const char* section{ };
		for( std::size_t index = 0; index < *m_model.row_count( ); ++index ) {
			const option_row_t& row = m_model.rows( )[ index ];
			if( row.m_page != static_cast< std::int32_t >( page ) )
				continue;

			if( row.m_heading ) {
				section = row.m_label;
				continue;
			}

			const char* name = m_model.name_of( static_cast< std::size_t >( row.m_id ) );
			add( sink, { row.m_label, row.m_description, section, name, row.m_section, row.m_id } );
		}
	}

	// -- opening and closing --

	void GameOptionsScreen::opened( ) {
		// every page is the same document: the one showing says which page this is.
		for( std::size_t page = 0; page < page_count; ++page ) {
			if( m_ui->showing( screen_ids[ page ] ) && m_page != static_cast< std::int32_t >( page ) ) {
				m_page = static_cast< std::int32_t >( page );
				m_settings->turn_page( m_handle );
			}
		}

		// nothing of the page before stays.
		m_model.cancel_capture( );
		m_model.forget_undo( );
		m_dropdown.close( );
		m_values.close( );
		m_editing = false;

		// the values now.
		read_display_sizes( );
		m_model.refresh( );
		show_client_rows( );
		take_pending_bind( );
		publish_opened( );
	}

	// the display's sizes for Resolution, read once they are known: too slow for a page switch on
	// Windows, and the game's own list doesn't change either. on Linux they are known once the game's
	// video started.
	void GameOptionsScreen::read_display_sizes( ) {
		if( m_model.has_display_sizes( ) )
			return;

		os::display_size_t sizes[ os::max_display_sizes ];
		m_model.set_display_sizes( sizes, os::display_sizes( sizes, os::max_display_sizes ) );
	}

	// the list glides down to the new row, as a section picked in the navigation does, and the row keeps in
	// view while it waits.
	void GameOptionsScreen::take_pending_bind( ) {
		const std::string command = m_pending_bind;
		m_pending_bind[ 0 ]       = '\0';
		if( command.empty( ) || m_page != static_cast< std::int32_t >( page_t::controls ) )
			return;

		// a setting's bind, or a custom action's.
		std::size_t option = m_model.add_setting_bind( command.c_str( ) );
		if( option == GameOptionsModel::no_option )
			option = m_model.find( command.c_str( ) );

		const std::int32_t section = m_model.find_section( page_t::controls, GameOptionsModel::keys_section );
		if( section < 0 )
			return;

		m_highlight = -1;
		m_focus     = static_cast< std::int32_t >( option );
		m_settings->set_subsection( m_handle, section, m_focus );
		m_model.begin_capture( option );
	}

	// -- the Settings rows' binds --

	bool GameOptionsScreen::clear_setting_bind( const char* command ) {
		const bool done = m_model.clear_command( command );
		if( done )
			publish( );

		return done;
	}

	bool GameOptionsScreen::press_value( settings::bind_kind_t kind, const settings::value_pair_t& pair,
	                                     bool pressed ) {
		const bool done = m_model.press_value( kind, pair, pressed );
		if( done )
			publish( );

		return done;
	}

	bool GameOptionsScreen::capture_setting_bind( const char* command ) {
		// a Settings row's bind, or a custom action's row, which may be new since the rows were made.
		settings::bind_kind_t kind{ };
		std::string           setting;
		if( !settings::parse_setting_bind( command, kind, setting ) ) {
			m_model.refresh( );
			if( m_model.find( command ) < GameOptionsModel::custom_action_base )
				return false;
		}

		// set first: the page's opened event takes it, whenever it comes; a Controls page that shows
		// already takes it now.
		copy_text( m_pending_bind, command );
		if( page_showing( page_t::controls ) && m_page == static_cast< std::int32_t >( page_t::controls ) ) {
			take_pending_bind( );
			publish( );

			return true;
		}

		if( open( page_t::controls ) )
			return true;

		m_pending_bind[ 0 ] = '\0';
		return false;
	}

	bool GameOptionsScreen::page_showing( page_t page ) const noexcept {
		return m_ui && m_ui->showing( screen_ids[ static_cast< std::size_t >( page ) ] );
	}

	bool GameOptionsScreen::open( page_t page ) {
		const auto index = static_cast< std::size_t >( page );
		if( m_handle == invalid_model || index >= page_count )
			return false;

		// Settings closes the list and the other pages first; the page starts at its top, as from the
		// navigation.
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
		m_settings->close_popups( );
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

}

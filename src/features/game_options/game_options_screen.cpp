#include "game_options_screen.h"

#include "client.h"
#include "custom_actions/custom_actions_page.h"
#include "display.h"
#include "keyboard_layout.h"
#include "settings/keyboard.h"
#include "settings/open_settings.h"
#include "settings/settings_keys.h"
#include "text.h"

#include <algorithm>
#include <cstring>
#include <vector>

// Keys & mouse: its document's rows and events, what shows, and opening it.
namespace p2sr::game_options {
	namespace {
		constexpr const char* refused{ "the UI refused their document or data" };

		// the row fields RML binds: {{ row.label }}, row.capturing and so on.
		const ui_field_t row_fields[]{
		    { "id", ui_value_t::integer, offsetof( option_row_t, m_id ), 0 },
		    { "kind", ui_value_t::integer, offsetof( option_row_t, m_kind ), 0 },
		    { "heading", ui_value_t::toggle, offsetof( option_row_t, m_heading ), 0 },
		    { "capturing", ui_value_t::toggle, offsetof( option_row_t, m_capturing ), 0 },
		    { "owned", ui_value_t::toggle, offsetof( option_row_t, m_owned ), 0 },
		    { "conflict", ui_value_t::toggle, offsetof( option_row_t, m_conflict ), 0 },
		    { "resettable", ui_value_t::toggle, offsetof( option_row_t, m_resettable ), 0 },
		    { "at_default", ui_value_t::toggle, offsetof( option_row_t, m_at_default ), 0 },
		    { "label", ui_value_t::text, offsetof( option_row_t, m_label ), sizeof( option_row_t::m_label ) },
		    { "description", ui_value_t::text, offsetof( option_row_t, m_description ),
		      sizeof( option_row_t::m_description ) },
		    { "note", ui_value_t::text, offsetof( option_row_t, m_note ), sizeof( option_row_t::m_note ) },
		    { "key_count", ui_value_t::integer, offsetof( option_row_t, m_key_count ), 0 },
		    { "other_count", ui_value_t::integer, offsetof( option_row_t, m_other_count ), 0 },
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

		// what the player's keyboard says on its keys. the game reads the layout once at its start too.
		void read_keyboard( ) {
			os::layout_key_t  layout[ os::typing_place_count ];
			const std::size_t keys = os::keyboard_layout( layout, os::typing_place_count );

			settings::set_keyboard( layout, keys );
		}
	}

	GameOptionsScreen::GameOptionsScreen( ) : SelfAdding{ "game_options", stage_t::menus } {
		needs< settings::OpenSettings >( );
	}

	GameOptionsScreen::~GameOptionsScreen( ) {
		remove( );
	}

	// -- installing --

	void GameOptionsScreen::install( ) {
		read_keyboard( );

		m_handle = ui( ).create_model( "game_options" );

		if( m_handle == invalid_model ) {
			fail( refused );
			return;
		}

		m_shown_rows.reserve( GameOptionsModel::max_rows );

		// the values are rows of Settings' pages; a press on one of this page moves the keyboard's focus there.
		settings( ).set_game_rows( &m_model );
		settings( ).set_page_press( member_callback< &GameOptionsScreen::press_settings_row >, this );

		if( !install_map( ) || !bind_model( ) || !add_to_settings( ) )
			fail( refused );

		// the display's sizes, now at the game's start: listing them takes 15 to 35 ms on Windows.
		read_display_sizes( );
		publish( );
	}

	void GameOptionsScreen::first_frame( ) {
		// SDL has the player's layout only once the game's window is there.
		read_keyboard( );
	}

	void GameOptionsScreen::remove( ) {
		if( m_handle == invalid_model )
			return;

		m_model.cancel_capture( );
		settings( ).set_game_rows( nullptr );
		settings( ).set_page_press( nullptr, nullptr );
		settings( ).unbind_navigation( m_handle );

		ui( ).close( screen_id );
		m_key_map.remove( );
		ui( ).destroy_model( m_handle );
		m_handle = invalid_model;
	}

	bool GameOptionsScreen::bind_model( ) {
		model_binder_t bind{ ui( ), m_handle, this };

		// the rows, and where the keyboard is on them.
		bind.list( "rows", row_fields, m_model.rows( ), *m_model.row_count( ) );
		bind.value( "capturing", m_capturing );
		bind.value( "map_view", m_map_view );
		bind.value( "highlight", m_highlight );
		bind.value( "focus", m_focus );
		bind.value( "focus_shown", m_focus_shown );

		// the undo bar.
		bind.value( "undo_shown", m_undo_shown );
		bind.value( "undo_flip", m_undo_flip );
		bind.value( "undo_text", m_undo_text );

		// each event edits the model, then the page shows the result.
		bind_page_events( bind );
		bind_key_events( bind );

		return bind.m_bound;
	}

	void GameOptionsScreen::bind_page_events( model_binder_t& bind ) {
		bind.event< &GameOptionsScreen::opened >( "opened" );
		bind.event< &GameOptionsScreen::left >( "left" );
		bind.event< &GameOptionsScreen::close >( "close" );

		// picking a section ends a search, as on the settings list.
		bind.event< &GameOptionsScreen::select_section >( "section" );

		// the key map as a picture or as rows.
		bind.event< &GameOptionsScreen::show_map >( "show_map" );

		// Restore defaults, and the undo bar: Undo, and its time running out.
		bind.event< &GameOptionsScreen::on_restore >( "restore" );
		bind.event< &GameOptionsScreen::on_undo >( "undo" );
		bind.event< &GameOptionsScreen::on_undo_over >( "undo_over" );

		// the keyboard, and a press on a key row; a capture takes its keys before they get here.
		bind.event< &GameOptionsScreen::key >( "key" );
		bind.event< &GameOptionsScreen::press_row >( "press_row" );
	}

	void GameOptionsScreen::on_restore( ) {
		// which rows does it change?
		const std::uint32_t edits = m_model.undo_serial( );
		m_model.restore_keys( );

		const bool keys = m_model.undo_serial( ) != edits;
		const bool rows = settings( ).restore_page_rows( );
		if( keys && !rows )
			settings( ).forget_page_undo( );
		if( keys || rows )
			m_rows_only = !keys;

		publish( );
	}

	// whether what Undo takes back is a Restore defaults that changed none of the keys.
	bool GameOptionsScreen::undoes_rows_only( ) const noexcept {
		return m_rows_only && settings( ).page_model( ).can_undo( );
	}

	void GameOptionsScreen::on_undo( ) {
		const bool keys = !undoes_rows_only( );

		// the rows first: they read the game again, which has the keys from before the undo until its next frame.
		settings( ).undo_page_rows( );
		if( keys )
			m_model.undo( );

		refresh_actions( );
		publish( );
	}

	// the bar goes. key edits can still be taken back, one after the other.
	void GameOptionsScreen::on_undo_over( ) {
		m_undo_over = true;
		settings( ).forget_page_undo( );
		publish( );
	}

	// -- the key map --

	bool GameOptionsScreen::install_map( ) {
		KeyMapScreen::page_t page{ };
		page.m_changed     = member_callback< &GameOptionsScreen::map_changed >;
		page.m_show_list   = member_callback< &GameOptionsScreen::list_from_map >;
		page.m_edit_action = member_callback< &GameOptionsScreen::edit_action >;
		page.m_steps       = member_callback< &GameOptionsScreen::steps_of >;
		page.m_context     = this;

		return m_key_map.install( ui( ), page );
	}

	bool GameOptionsScreen::map_shown( ) const noexcept {
		return m_map_view && settings( ).subsection( m_handle ) == key_section && !settings( ).search( ).searching( );
	}

	void GameOptionsScreen::show_map( bool map ) {
		m_map_view  = map;
		m_highlight = -1;
		settings( ).set_subsection( m_handle, key_section, -1, true );
		publish( );
	}

	void GameOptionsScreen::map_changed( ) {
		// a new edit: Undo takes back this one alone, and the custom actions' list has what it changed.
		if( m_model.undo_serial( ) + settings( ).page_undo_serial( ) != m_undo_serial ) {
			settings( ).forget_page_undo( );
			refresh_actions( );
		}

		publish( );
	}

	void GameOptionsScreen::refresh_actions( ) {
		get< custom_actions::CustomActionsPage >( ).refresh( );
	}

	void GameOptionsScreen::list_from_map( ) {
		show_map( false );
	}

	void GameOptionsScreen::edit_action( std::uint32_t action ) {
		reveal( action_section( ), static_cast< std::int32_t >( action ) );
	}

	std::string GameOptionsScreen::steps_of( std::uint32_t action ) {
		return get< custom_actions::CustomActionsPage >( ).steps_text( action );
	}

	bool GameOptionsScreen::set_action_condition( std::uint32_t action, settings::condition_t condition ) {
		KeyEditor  editor{ m_model };
		const bool done = editor.set_condition( action, condition );
		publish( );

		return done;
	}

	// -- a key row's controls --

	void GameOptionsScreen::bind_key_events( model_binder_t& bind ) {
		bind.event< &GameOptionsScreen::on_capture >( "capture" );
		bind.event< &GameOptionsScreen::on_clear >( "clear" );
		bind.event< &GameOptionsScreen::on_reset >( "reset" );

		// one key of the row, and what else its keys do: one of them off its key.
		bind.event< &GameOptionsScreen::on_remove >( "remove" );
		bind.event< &GameOptionsScreen::on_remove_other >( "remove_other" );

		// a Your keys entry's row or custom action.
		bind.event< &GameOptionsScreen::go_to >( "go_to" );

		// the capture's key, mouse button or wheel notch (ui_capture), and its Cancel.
		bind.event( "captured", member_callback< &GameOptionsScreen::on_captured > );
		bind.event< &GameOptionsScreen::on_cancel >( "cancel" );
	}

	void GameOptionsScreen::on_capture( std::size_t option ) {
		m_model.begin_capture( option );
		publish( );
	}

	// Undo then takes back this edit alone.
	void GameOptionsScreen::on_clear( std::size_t option ) {
		settings( ).forget_page_undo( );
		m_model.clear_key( option );
		publish( );
	}

	void GameOptionsScreen::on_reset( std::size_t option ) {
		settings( ).forget_page_undo( );
		m_model.reset( option );
		publish( );
	}

	void GameOptionsScreen::on_remove( std::size_t option, std::int32_t code ) {
		settings( ).forget_page_undo( );
		m_model.remove_key( option, code );
		publish( );
	}

	void GameOptionsScreen::on_remove_other( std::size_t option, std::size_t index ) {
		settings( ).forget_page_undo( );
		m_model.remove_other( option, index );
		publish( );
	}

	void GameOptionsScreen::on_captured( const char* const* arguments, std::size_t count ) {
		const std::int32_t code = settings::key_from_capture( arguments, count );

		if( !m_model.capturing( ) )
			return;

		// the picture goes to the key that got something to do.
		const std::uint32_t edits = m_model.undo_serial( );
		if( m_model.capture_key( code ) && map_shown( ) )
			m_key_map.select_key( code );

		if( m_model.undo_serial( ) != edits )
			settings( ).forget_page_undo( );

		publish( );
	}

	void GameOptionsScreen::on_cancel( ) {
		m_model.cancel_capture( );
		publish( );
	}

	// -- in Settings --

	settings::SettingsScreen& GameOptionsScreen::settings( ) const {
		return get< settings::OpenSettings >( ).screen( );
	}

	// the page sits in Settings' navigation, which the document shows too, and its rows in the search.
	bool GameOptionsScreen::add_to_settings( ) {
		if( !settings( ).bind_navigation( m_handle ) || !settings( ).bind_search( m_handle ) )
			return false;

		if( !ui( ).add_screen( screen_id, document ) || !settings( ).add_page( page_id, title, screen_id ) )
			return false;

		settings::search_source_t search{ };
		search.m_entries = member_callback< &GameOptionsScreen::search_entries >;
		search.m_show    = member_callback< &GameOptionsScreen::reveal >;
		search.m_context = this;

		return settings( ).add_search_source( page_id, search );
	}

	void GameOptionsScreen::search_entries( settings::search_add_fn_t add, void* sink ) {
		if( *m_model.row_count( ) == 0 )
			m_model.refresh( );

		// the keys, by what they do and their command.
		const char* group{ };
		for( std::size_t index = 0; index < *m_model.row_count( ); ++index ) {
			const option_row_t& row = m_model.rows( )[ index ];
			if( row.m_heading ) {
				group = row.m_label;
				continue;
			}

			const char* name = m_model.name_of( static_cast< std::size_t >( row.m_id ) );
			add( sink, { row.m_label, row.m_description, group, name, key_section, row.m_id } );
		}

		// Settings' own rows, then the custom actions.
		settings( ).page_entries( page_id, first_settings_section, add, sink );
		get< custom_actions::CustomActionsPage >( ).search_entries( action_section( ), add, sink );
	}

	std::int32_t GameOptionsScreen::action_section( ) const noexcept {
		return first_settings_section + settings( ).page_section_count( page_id );
	}

	// -- what shows --

	void GameOptionsScreen::fill( ) {
		if( m_handle == invalid_model )
			return;

		read_display_sizes( );
		m_model.refresh( );
		settings( ).show_page_rows( page_id );
		publish( );
		m_key_map.publish( );
	}

	// a value the keyboard or a command set shows on Settings' rows too.
	void GameOptionsScreen::publish( ) {
		if( m_handle == invalid_model )
			return;

		prepare( );
		m_shown_rows.assign( m_model.rows( ), m_model.rows( ) + *m_model.row_count( ) );
		ui( ).dirty_all( m_handle );
		settings( ).game_rows_changed( );

		if( map_shown( ) )
			m_key_map.publish( );
	}

	// only what opening the page changes is shown again, and the rows only when reading the binds again
	// changed them: reading every row again takes about 15 ms.
	void GameOptionsScreen::publish_opened( ) {
		if( m_handle == invalid_model )
			return;

		prepare( );
		constexpr const char* names[]{ "capturing", "highlight", "focus", "focus_shown", "undo_shown", "undo_flip", "undo_text", "map_view" };
		for( const char* name : names )
			ui( ).dirty( m_handle, name );

		m_key_map.publish( );

		const std::size_t count = *m_model.row_count( );
		const bool        same  = m_shown_rows.size( ) == count &&
		                  std::memcmp( m_shown_rows.data( ), m_model.rows( ), count * sizeof( option_row_t ) ) == 0;
		if( same )
			return;

		m_shown_rows.assign( m_model.rows( ), m_model.rows( ) + count );
		ui( ).dirty( m_handle, "rows" );
	}

	void GameOptionsScreen::prepare( ) {
		settings( ).set_page_sections( page_id, action_section( ) + 1 );

		// the bars. a key edit says what it was, Restore defaults the same for both kinds of rows.
		const bool keys = m_model.can_undo( ) && !undoes_rows_only( );
		m_capturing     = m_model.capturing( );

		// a new undoable edit: its time starts over.
		const std::uint32_t serial = m_model.undo_serial( ) + settings( ).page_undo_serial( );
		if( m_undo_serial != serial ) {
			m_undo_flip = !m_undo_flip;
			m_undo_over = false;
		}

		m_undo_serial = serial;
		m_undo_shown  = !m_undo_over && ( keys || settings( ).page_model( ).can_undo( ) );
		if( m_undo_shown )
			copy_text( m_undo_text, keys ? m_model.undo_text( ) : "Restored the defaults" );
	}

	// -- going to a row --

	bool GameOptionsScreen::select_section( std::int32_t section ) {
		if( m_handle == invalid_model || section < 0 )
			return false;

		// the keyboard goes on from the section's first row.
		focus_section( section );
		m_focus_shown = false;

		// coming from the key map's picture the list fades in where it should be, without scrolling there.
		settings( ).set_subsection( m_handle, section, -1, map_shown( ) );
		publish( );

		return true;
	}

	bool GameOptionsScreen::reveal( std::int32_t section, std::int32_t item ) {
		if( section < 0 || !open( ) )
			return false;

		// one of Settings' rows, a custom action, or a key row: the page opens there, with the row in view.
		if( settings::SettingsScreen::page_row( item ) )
			return settings( ).show_page_row( m_handle, page_id, section, item );

		if( section == action_section( ) ) {
			settings( ).set_subsection( m_handle, section, -1, true );
			return get< custom_actions::CustomActionsPage >( ).show_action( item );
		}

		// the custom actions may have changed on their own section since.
		m_model.relist( );
		settings( ).set_subsection( m_handle, section, item, true );

		// on the picture, the key, or the first one that does what the row does.
		if( map_shown( ) ) {
			const auto               option = static_cast< std::size_t >( item );
			const bound_key_t* const key    = m_model.bound_key( option );
			const char* const        name   = m_model.name_of( option );

			if( key )
				m_key_map.select_key( key->m_code );
			else if( name )
				m_key_map.select_command( name );
		}
		else
			m_highlight = item;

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
		case key_source_t::game: {
			const auto row = static_cast< std::int32_t >( m_model.find( job.m_target.c_str( ) ) );
			return !job.m_target.empty( ) && row_of( row ) && reveal( key_section, row );
		}

		case key_source_t::setting:
			return go_to_setting( job.m_target );

		case key_source_t::action:
		case key_source_t::remap:
			return reveal( action_section( ), static_cast< std::int32_t >( job.m_action ) );
		}

		return false;
	}

	// a game option's row (cl_fov), or a setting's, on whichever page it is.
	bool GameOptionsScreen::go_to_setting( const std::string& name ) {
		if( std::size_t option{ }; m_model.find_row( name.c_str( ), option ) )
			return settings( ).reveal_setting( settings::game_row_base + static_cast< setting_id_t >( option ) );

		const setting_id_t setting = config( ).find( name.c_str( ) );
		return setting != invalid_setting && settings( ).reveal_setting( setting );
	}

	// -- opening and closing --

	void GameOptionsScreen::opened( ) {
		// nothing of the last visit stays.
		m_model.cancel_capture( );
		m_model.forget_undo( );
		settings( ).forget_page_undo( );
		m_key_map.opened( );

		// the values and keys now.
		read_display_sizes( );
		m_model.refresh( );
		settings( ).show_page_rows( page_id );
		refresh_actions( );

		take_pending_bind( );
		publish_opened( );
	}

	void GameOptionsScreen::left( ) {
		m_key_map.left( );
	}

	// the display's sizes for Resolution, read once they are known: too slow for a page switch on
	// Windows, and the game's own list doesn't change either. on Linux they are known once the game's
	// video started.
	void GameOptionsScreen::read_display_sizes( ) {
		if( m_model.display_sizes_known( ) )
			return;

		os::display_size_t sizes[ os::max_display_sizes ];
		m_model.set_display_sizes( sizes, os::display_sizes( sizes, os::max_display_sizes ) );
	}

	// the list glides down to the new row, as a section picked in the navigation does, and the row keeps in
	// view while it waits.
	void GameOptionsScreen::take_pending_bind( ) {
		const std::string command = m_pending_bind;
		m_pending_bind[ 0 ]       = '\0';
		if( command.empty( ) )
			return;

		// a setting's bind, or a custom action's.
		std::size_t option = m_model.add_setting_bind( command.c_str( ) );
		if( option == GameOptionsModel::no_option )
			option = m_model.find( command.c_str( ) );

		m_highlight = -1;
		m_focus     = static_cast< std::int32_t >( option );
		settings( ).focus_page_row( invalid_setting, false );
		settings( ).set_subsection( m_handle, key_section, m_focus );
		m_model.begin_capture( option );
	}

	bool GameOptionsScreen::open( ) {
		if( m_handle == invalid_model )
			return false;

		// Settings closes the list and the other pages first; the page starts at its top, as from the
		// navigation.
		m_highlight = -1;
		m_focus     = -1;
		settings( ).focus_page_row( invalid_setting, false );

		return settings( ).show_page( page_id );
	}

	void GameOptionsScreen::close( ) {
		if( m_handle == invalid_model )
			return;

		m_model.cancel_capture( );
		if( m_key_map.waiting( ) )
			m_key_map.stop_waiting( );

		settings( ).close_popups( );
		settings( ).end_search( );
		ui( ).close( screen_id );
	}

	bool GameOptionsScreen::showing( ) const noexcept {
		return ui( ).showing( screen_id );
	}
}

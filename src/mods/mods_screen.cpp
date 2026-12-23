// the Mods page: its list, a mod's settings in its place, the keys and "Quit to apply".
#include "mods_screen.h"

#include "callback.h"
#include "screen_input.h"
#include "shell.h"
#include "text.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <system_error>

namespace p2sr::mods {
	namespace {
		// the row fields RML binds: {{ mod.name }}, mod.state and so on.
		const ui_field_t row_fields[]{
		    { "index", ui_value_t::integer, offsetof( mod_row_t, m_index ), 0 },
		    { "state", ui_value_t::integer, offsetof( mod_row_t, m_state ), 0 },
		    { "native", ui_value_t::toggle, offsetof( mod_row_t, m_native ), 0 },
		    { "practice_only", ui_value_t::toggle, offsetof( mod_row_t, m_practice_only ), 0 },
		    { "switchable", ui_value_t::toggle, offsetof( mod_row_t, m_switchable ), 0 },
		    { "enabled", ui_value_t::toggle, offsetof( mod_row_t, m_enabled ), 0 },
		    { "pending", ui_value_t::toggle, offsetof( mod_row_t, m_pending ), 0 },
		    { "first_party", ui_value_t::toggle, offsetof( mod_row_t, m_first_party ), 0 },
		    { "unverified", ui_value_t::toggle, offsetof( mod_row_t, m_unverified ), 0 },
		    { "focused", ui_value_t::toggle, offsetof( mod_row_t, m_focused ), 0 },
		    { "settings", ui_value_t::toggle, offsetof( mod_row_t, m_settings ), 0 },
		    { "name", ui_value_t::text, offsetof( mod_row_t, m_name ), sizeof( mod_row_t::m_name ) },
		    { "version", ui_value_t::text, offsetof( mod_row_t, m_version ), sizeof( mod_row_t::m_version ) },
		    { "author", ui_value_t::text, offsetof( mod_row_t, m_author ), sizeof( mod_row_t::m_author ) },
		    { "state_name", ui_value_t::text, offsetof( mod_row_t, m_state_name ), sizeof( mod_row_t::m_state_name ) },
		    { "detail", ui_value_t::text, offsetof( mod_row_t, m_detail ), sizeof( mod_row_t::m_detail ) },
		    { "note", ui_value_t::text, offsetof( mod_row_t, m_note ), sizeof( mod_row_t::m_note ) },
		};
	}

	void mod_row( const mod_status_t& status, mod_row_t& row ) noexcept {
		const mod_state_t state = mod_state( status );
		row                     = { };
		row.m_state             = static_cast< std::int32_t >( state );
		row.m_native            = status.m_native;
		row.m_practice_only     = status.m_practice_only;
		row.m_switchable        = status.m_switch != invalid_setting;
		row.m_enabled           = status.m_enabled;
		row.m_pending           = switch_pending( status );
		row.m_first_party       = status.m_first_party;
		row.m_unverified        = status.m_native && !status.m_first_party;
		copy_text( row.m_id, status.m_id );
		copy_text( row.m_name, status.m_name.empty( ) ? status.m_id : status.m_name );
		copy_text( row.m_version, status.m_version );
		copy_text( row.m_author, status.m_author );

		// the loader's name reads inside a sentence; the page shows it on its own.
		copy_text( row.m_state_name, mod_state_name( state ) );
		row.m_state_name[ 0 ] =
		    static_cast< char >( std::toupper( static_cast< unsigned char >( row.m_state_name[ 0 ] ) ) );

		// what the player most needs to read: why it isn't running, else what it is.
		switch( state ) {
		case mod_state_t::failed:
			copy_text( row.m_detail, status.m_error );
			break;

		case mod_state_t::off:
			copy_text( row.m_detail, status.m_off );
			break;

		case mod_state_t::off_in_run:
			copy_text( row.m_detail, "Practice only: it runs in Practice mode." );
			break;

		default:
			// the mod's own line (set_status), else what it is.
			copy_text( row.m_detail, status.m_status_text.empty( ) ? status.m_description : status.m_status_text );
			break;
		}

		if( row.m_pending )
			copy_text( row.m_note, status.m_enabled ? "Loads at the next start" : "Stays off from the next start" );
	}

	ModsScreen::~ModsScreen( ) {
		remove( );
	}

	// -- installing --

	bool ModsScreen::install( const mods_sources_t& sources ) {
		if( m_model != invalid_model )
			return true;
		if( !sources.m_ui || !sources.m_status )
			return false;

		m_sources = sources;
		copy_text( m_folder, sources.m_folder );
		m_can_quit = sources.m_quit != nullptr;

		// its model, with its place in Settings.
		Ui& ui  = *sources.m_ui;
		m_model = ui.create_model( model_name );
		if( m_model == invalid_model )
			return false;

		bool bound = bind_model( );
		if( sources.m_settings )
			bound = bound && add_to_settings( *sources.m_settings );

		// the mode, the screen and the first list.
		const auto on_mode = member_callback< &ModsScreen::on_mode >;
		if( sources.m_events )
			m_listening = sources.m_events->add_listener< mode_changed_event_t >( on_mode, this );

		bound = bound && ui.add_screen( screen_id, document );
		refresh( );

		return bound;
	}

	bool ModsScreen::bind_model( ) {
		model_binder_t bind{ *m_sources.m_ui, m_model, this };
		bind.list( "mods", row_fields, m_rows.data( ), m_count );
		bind.value( "status", m_status );
		bind.value( "notice", m_notice );
		bind.value( "folder", m_folder );
		bind.value( "focus_shown", m_focus_shown );
		bind.value( "pending", m_pending );
		bind.value( "confirm", m_confirm );
		bind.value( "can_quit", m_can_quit );
		bind.value( "viewing", m_viewing );
		bind.value( "view_name", m_view_name );
		bind.value( "view_version", m_view_version );
		bind_events( bind );

		return bind.m_bound;
	}

	void ModsScreen::bind_events( model_binder_t& bind ) {
		bind.event< &ModsScreen::toggle >( "toggle" );

		// a click on a row moves the keys there; one in the navigation shows it.
		bind.event< &ModsScreen::focus >( "point" );

		// a mod's settings: its button, the navigation, and Back.
		bind.event< &ModsScreen::show_settings >( "open_settings" );
		bind.event< &ModsScreen::pick >( "pick" );
		bind.event< &ModsScreen::back >( "back" );
		bind.event< &ModsScreen::opened >( "opened" );
		bind.event< &ModsScreen::left >( "left" );

		bind.event< &ModsScreen::key >( "key" );
		bind.event< &ModsScreen::set_editing >( "editing" );
		bind.event< &ModsScreen::quit >( "quit" );
		bind.event< &ModsScreen::cancel_quit >( "cancel_quit" );
		bind.event< &ModsScreen::open_folder >( "open_folder" );
		bind.event< &ModsScreen::close >( "close" );
	}

	// "off in Run mode" follows the mode.
	void ModsScreen::on_mode( const mode_changed_event_t& ) {
		refresh( );
	}

	void ModsScreen::left( ) {
		m_left = true;
	}

	void ModsScreen::show_settings( std::int32_t index ) {
		open_settings( index );
	}

	void ModsScreen::set_editing( bool editing ) {
		m_editing = editing;
	}

	// -- in Settings' navigation and search --

	// the search finds each mod by its name (section 0, by its row) and each mod's settings under its
	// name (section 1, by the setting), which open on that mod's settings.
	bool ModsScreen::add_to_settings( settings::SettingsScreen& settings ) {
		if( !settings.bind_navigation( m_model ) || !settings.bind_search( m_model ) )
			return false;
		if( !settings.add_page( page_id, "Mods", screen_id ) )
			return false;

		settings::search_source_t search{ };
		search.m_entries = member_callback< &ModsScreen::search_entries >;
		search.m_show    = member_callback< &ModsScreen::show_result >;
		search.m_context = this;

		return settings.add_search_source( page_id, search );
	}

	namespace {
		// where search_entries' results go, for its mods' settings.
		struct settings_sink_t {
			settings::search_add_fn_t m_add;
			void*                     m_sink;
		};

		void add_setting( void* context, const settings::search_entry_t& entry ) {
			const auto&              to  = *static_cast< settings_sink_t* >( context );
			settings::search_entry_t row = entry;
			row.m_section_index          = 1;
			to.m_add( to.m_sink, row );
		}
	}

	void ModsScreen::search_entries( settings::search_add_fn_t add, void* sink ) const {
		for( std::size_t index = 0; index < m_count; ++index ) {
			const mod_row_t&         row = m_rows[ index ];
			settings::search_entry_t entry{ };
			entry.m_label       = row.m_name;
			entry.m_description = row.m_detail;
			entry.m_keywords    = row.m_author;
			entry.m_item        = row.m_index;
			add( sink, entry );
		}

		settings_sink_t rows{ add, sink };
		m_sources.m_settings->page_entries( page_id, &add_setting, &rows );
	}

	bool ModsScreen::show_result( std::int32_t section, std::int32_t item ) {
		const std::int32_t page = page_index( );
		if( page < 0 )
			return false;

		// on the page already, it stays: opening it again would go to the list.
		const bool opening = !m_sources.m_ui->showing( screen_id );
		if( opening && !m_sources.m_settings->show( page ) )
			return false;

		if( section == 0 ) {
			back( );
			focus( item, true );

			return true;
		}

		// a mod's setting: that mod's settings, the row in view.
		refresh( );
		const auto            setting = static_cast< setting_id_t >( item );
		const setting_info_t* info    = m_sources.m_config ? m_sources.m_config->info( setting ) : nullptr;
		for( std::size_t index = 0; info && info->m_owner && index < m_count; ++index ) {
			if( std::strcmp( m_rows[ index ].m_id, info->m_owner ) == 0 )
				return open_settings( static_cast< std::int32_t >( index ), setting );
		}

		return false;
	}

	void ModsScreen::remove( ) {
		if( m_listening )
			m_sources.m_events->remove_listener< mode_changed_event_t >( member_callback< &ModsScreen::on_mode >,
			                                                             this );

		if( m_model != invalid_model ) {
			if( m_sources.m_settings )
				m_sources.m_settings->unbind_navigation( m_model );

			m_sources.m_ui->close( screen_id );
			m_sources.m_ui->destroy_model( m_model );
		}

		m_listening = false;
		m_model     = invalid_model;
		m_count     = 0;
	}

	// -- the list --

	void ModsScreen::refresh( ) {
		if( m_model == invalid_model )
			return;

		const std::vector< mod_status_t > mods = m_sources.m_status( m_sources.m_context );
		std::size_t                       loaded{ };
		std::size_t                       failed{ };
		bool                              pending{ };
		m_count = 0;

		// a row per mod.
		for( const mod_status_t& mod : mods ) {
			if( m_count >= max_mods )
				break;

			mod_row_t& row = m_rows[ m_count ];
			mod_row( mod, row );
			row.m_index           = static_cast< std::int32_t >( m_count );
			row.m_settings        = m_sources.m_settings && m_sources.m_settings->any_rows( mod.m_id.c_str( ) );
			m_switches[ m_count ] = mod.m_switch;

			loaded += mod.m_loaded ? 1 : 0;
			failed += mod_state( mod ) == mod_state_t::failed ? 1 : 0;
			pending = pending || row.m_pending;
			++m_count;
		}

		// the question and the focus only where they still fit.
		m_pending = pending;
		m_confirm = m_confirm && pending;
		if( m_focus >= static_cast< std::int32_t >( m_count ) )
			m_focus = m_count > 0 ? static_cast< std::int32_t >( m_count ) - 1 : 0;

		mark_focus( );

		// the rest of the page.
		if( viewed_gone( ) )
			back( );

		show_texts( mods.size( ), loaded, failed );
		m_sources.m_ui->dirty_all( m_model );
	}

	// the mod whose settings show is gone, or has none now.
	bool ModsScreen::viewed_gone( ) const noexcept {
		const auto viewed = static_cast< std::size_t >( m_viewing );
		if( m_viewing < 0 )
			return false;
		if( viewed >= m_count || !m_rows[ viewed ].m_settings )
			return true;

		return std::strcmp( m_rows[ viewed ].m_id, m_view_id ) != 0;
	}

	void ModsScreen::show_texts( std::size_t mods, std::size_t loaded, std::size_t failed ) {
		if( mods == 0 )
			copy_text( m_status, "No mods" );
		else if( failed > 0 )
			std::snprintf( m_status, sizeof( m_status ), "%zu loaded, %zu failed", loaded, failed );
		else
			std::snprintf( m_status, sizeof( m_status ), "%zu of %zu loaded", loaded, mods );

		// mods load once per start, so the screen always says when a switch counts.
		const char* notice = "Mods load when the game starts: a switch applies at the next start.";
		if( m_sources.m_safe_mode )
			notice = "Safe mode (-p2sr_safe): no mod was loaded this start. Switches still apply at the next start.";
		else if( m_pending )
			notice = "Your changes apply the next time the game starts.";

		copy_text( m_notice, notice );
	}

	bool ModsScreen::toggle( std::size_t index ) {
		Config* config = m_sources.m_config;
		if( index >= m_count || !config || m_switches[ index ] == invalid_setting )
			return false;

		const setting_id_t setting = m_switches[ index ];
		if( !config->set_toggle( setting, !config->toggle( setting ) ) )
			return false;

		refresh( );
		return true;
	}

	void ModsScreen::mark_focus( ) {
		for( std::size_t index = 0; index < m_count; ++index )
			m_rows[ index ].m_focused = static_cast< std::int32_t >( index ) == m_focus;
	}

	void ModsScreen::focus( std::int32_t index, bool shown ) {
		if( m_model == invalid_model || index < 0 || index >= static_cast< std::int32_t >( m_count ) )
			return;

		m_focus       = index;
		m_focus_shown = shown;
		mark_focus( );
		m_sources.m_ui->dirty( m_model, "mods" );
		m_sources.m_ui->dirty( m_model, "focus_shown" );
	}

	// -- the keys --

	bool ModsScreen::searching( ) const noexcept {
		return m_sources.m_settings && m_sources.m_settings->search( ).searching( );
	}

	void ModsScreen::key( std::int32_t key, bool shift ) {
		if( key == ui_key::escape ) {
			escape( );
			return;
		}

		// the quit question takes Enter as its answer, and nothing else.
		if( m_confirm ) {
			if( key == ui_key::enter || key == ui_key::numpad_enter )
				quit( );

			return;
		}

		// the search field's keys are its own, and the search lists its matches.
		if( m_editing || searching( ) )
			return;

		if( m_viewing >= 0 ) {
			settings_key( key, shift );
			return;
		}

		switch( key ) {
		case ui_key::page_up:
		case ui_key::page_down:
			turn_page( key == ui_key::page_up ? -1 : 1 );
			return;

		case ui_key::up:
		case ui_key::down:
		case ui_key::home:
		case ui_key::end:
			move_focus( key );
			return;

		case ui_key::left:
		case ui_key::right:
		case ui_key::enter:
		case ui_key::numpad_enter:
		case ui_key::space:
			act_on_focused( key, shift );
			return;

		default:
			return;
		}
	}

	void ModsScreen::move_focus( std::int32_t key ) {
		if( m_count == 0 )
			return;

		// the first press shows where the keys are.
		const auto   last = static_cast< std::int32_t >( m_count ) - 1;
		std::int32_t row  = m_focus;
		if( m_focus_shown && key == ui_key::up )
			row = std::max( m_focus - 1, std::int32_t{ 0 } );
		else if( m_focus_shown && key == ui_key::down )
			row = std::min( m_focus + 1, last );
		else if( m_focus_shown )
			row = key == ui_key::home ? 0 : last;

		focus( row, true );
	}

	// Left turns the focused mod off, Right on, the other keys switch it.
	void ModsScreen::act_on_focused( std::int32_t key, bool shift ) {
		if( m_count == 0 )
			return;
		if( !m_focus_shown ) {
			focus( m_focus, true );
			return;
		}

		// Shift+Enter: its settings, the keys on their first row.
		const bool enter = key == ui_key::enter || key == ui_key::numpad_enter;
		if( enter && shift ) {
			if( open_settings( m_focus ) )
				m_sources.m_settings->page_focus_edge( -1 );

			return;
		}

		const auto focused  = static_cast< std::size_t >( m_focus );
		const bool sideways = key == ui_key::left || key == ui_key::right;
		if( !sideways || m_rows[ focused ].m_enabled != ( key == ui_key::right ) )
			toggle( focused );
	}

	// Escape closes what is open first: the quit question, a search, a popup, a mod's settings, then
	// the page.
	void ModsScreen::escape( ) {
		if( m_confirm )
			cancel_quit( );
		else if( searching( ) )
			m_sources.m_settings->end_search( );
		else if( m_viewing >= 0 && m_sources.m_settings->values( ).showing( ) )
			m_sources.m_settings->values( ).close( );
		else if( m_viewing >= 0 && m_sources.m_settings->places( ).showing( ) )
			m_sources.m_settings->places( ).close( );
		else if( m_viewing >= 0 ) {
			back( );
			focus( m_focus, true );
		}
		else
			close( );
	}

	void ModsScreen::settings_key( std::int32_t key, bool shift ) {
		settings::SettingsScreen& settings = *m_sources.m_settings;
		const bool                enter = key == ui_key::enter || key == ui_key::numpad_enter || key == ui_key::space;
		const bool                acts  = enter || key == ui_key::left || key == ui_key::right;
		switch( key ) {
		case ui_key::up:
		case ui_key::down:
			settings.move_page_focus( key == ui_key::up ? -1 : 1 );
			return;

		case ui_key::home:
		case ui_key::end:
			settings.page_focus_edge( key == ui_key::home ? -1 : 1 );
			return;

		case ui_key::page_up:
		case ui_key::page_down:
			turn_page( key == ui_key::page_up ? -1 : 1 );
			return;

		default:
			// a row's key with none focused yet takes the first row.
			if( !settings.page_row_key( key, shift ) && acts )
				settings.page_focus_edge( -1 );

			return;
		}
	}

	bool ModsScreen::open_settings( std::int32_t index, setting_id_t highlight ) {
		settings::SettingsScreen* settings = m_sources.m_settings;
		if( m_model == invalid_model || !settings )
			return false;

		if( index < 0 || index >= static_cast< std::int32_t >( m_count ) )
			return false;

		const mod_row_t& row = m_rows[ static_cast< std::size_t >( index ) ];
		if( !row.m_settings || !settings->show_page_rows( page_id, nullptr, 0, row.m_id ) )
			return false;

		// another mod's settings in place of one: they fade in again.
		if( m_viewing >= 0 && m_viewing != index )
			settings->turn_page( m_model );

		m_viewing = index;
		m_left    = false;
		copy_text( m_view_id, row.m_id );
		copy_text( m_view_name, row.m_name );
		copy_text( m_view_version, row.m_version );
		m_confirm = false;

		// the list keeps this mod as its keyboard's row for the way back.
		m_focus       = index;
		m_focus_shown = false;
		mark_focus( );

		// the view's heading at the top, or the match in view under it.
		const std::int32_t shown = place_of( highlight );

		settings->highlight_page_row( highlight );
		settings->set_subsection( m_model, 0, shown, true );

		Ui& ui = *m_sources.m_ui;
		ui.dirty( m_model, "viewing" );
		ui.dirty( m_model, "view_name" );
		ui.dirty( m_model, "view_version" );
		ui.dirty( m_model, "confirm" );
		ui.dirty( m_model, "mods" );
		ui.dirty( m_model, "focus_shown" );

		return true;
	}

	std::int32_t ModsScreen::place_of( setting_id_t setting ) const {
		if( setting == invalid_setting )
			return -1;

		const settings::SettingsModel& model = m_sources.m_settings->page_model( );
		const auto                     kind  = static_cast< std::int32_t >( settings::row_kind_t::setting );
		std::int32_t                   place{ -1 };
		for( std::size_t at = 0; at < *model.row_count( ); ++at ) {
			const auto& row = model.rows( )[ at ];
			if( row.m_kind == kind && row.m_id == static_cast< std::int32_t >( setting ) )
				place = row.m_index;
		}

		return place;
	}

	void ModsScreen::back( ) {
		if( m_viewing < 0 )
			return;

		m_viewing = -1;
		if( settings::SettingsScreen* settings = m_sources.m_settings ) {
			settings->close_popups( );
			settings->highlight_page_row( invalid_setting );
			settings->focus_page_row( invalid_setting, false );
		}

		if( m_model != invalid_model )
			m_sources.m_ui->dirty( m_model, "viewing" );
	}

	void ModsScreen::pick( std::int32_t index ) {
		if( index < 0 || index >= static_cast< std::int32_t >( m_count ) )
			return;
		if( m_rows[ static_cast< std::size_t >( index ) ].m_settings ) {
			open_settings( index );
			return;
		}

		back( );
		focus( index, true );
	}

	void ModsScreen::opened( ) {
		refresh( );
		if( m_left )
			back( );

		m_left = false;
	}

	std::int32_t ModsScreen::page_index( ) const noexcept {
		const settings::SettingsScreen* settings = m_sources.m_settings;
		for( std::size_t index = 0; settings && index < settings->page_count( ); ++index ) {
			if( std::strcmp( settings->pages( )[ index ].m_id, page_id ) == 0 )
				return static_cast< std::int32_t >( index );
		}

		return -1;
	}

	void ModsScreen::turn_page( std::int32_t direction ) {
		if( m_sources.m_settings )
			m_sources.m_settings->turn_from( page_id, direction );
	}

	// -- Quit to apply, the folder, opening and closing --

	bool ModsScreen::quit( ) {
		if( m_model == invalid_model || !m_pending || !m_sources.m_quit )
			return false;

		if( !m_confirm ) {
			m_confirm = true;
			m_sources.m_ui->dirty( m_model, "confirm" );

			return false;
		}

		m_confirm = false;
		m_sources.m_ui->dirty( m_model, "confirm" );

		return m_sources.m_quit( m_sources.m_quit_context );
	}

	void ModsScreen::cancel_quit( ) {
		if( m_model == invalid_model || !m_confirm )
			return;

		m_confirm = false;
		m_sources.m_ui->dirty( m_model, "confirm" );
	}

	bool ModsScreen::open_folder( ) {
		if( !m_folder[ 0 ] )
			return false;

		// a client without mods yet may have no folder for them.
		std::error_code error;
		std::filesystem::create_directories( std::filesystem::u8path( m_folder ), error );

		return os::open_folder( m_folder );
	}

	bool ModsScreen::open( ) {
		refresh( );

		return m_model != invalid_model && m_sources.m_ui->open( screen_id );
	}

	void ModsScreen::close( ) {
		back( );
		m_confirm     = false;
		m_focus_shown = false;

		if( m_model != invalid_model )
			m_sources.m_ui->close( screen_id );
	}
}

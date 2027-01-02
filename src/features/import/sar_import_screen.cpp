#include "sar_import_screen.h"

#include "client.h"
#include "client_callbacks.h"
#include "display_format.h"
#include "find_or_add.h"
#include "livesplit_import.h"
#include "menus/runner_checklist.h"
#include "sar_import.h"
#include "screen_input.h"
#include "settings/button_row.h"
#include "settings/open_settings.h"
#include "settings/settings_model.h"
#include "text.h"

#include <algorithm>
#include <cstddef>
#include <cstdlib>

namespace p2sr::sar_import {
	namespace {
		constexpr const char* settings_row{ "tool_sar_import" };

		const ui_field_t row_fields[]{
		    { "row", ui_value_t::integer, offsetof( review_line_t, m_row ), 0 },
		    { "turn", ui_value_t::integer, offsetof( review_line_t, m_turn ), 0 },
		    { "heading", ui_value_t::toggle, offsetof( review_line_t, m_heading ), 0 },
		    { "note", ui_value_t::toggle, offsetof( review_line_t, m_note ), 0 },
		    { "matched", ui_value_t::toggle, offsetof( review_line_t, m_matched ), 0 },
		    { "depth", ui_value_t::integer, offsetof( review_line_t, m_depth ), 0 },
		    { "on", ui_value_t::toggle, offsetof( review_line_t, m_on ), 0 },
		    { "switch", ui_value_t::toggle, offsetof( review_line_t, m_switch ), 0 },
		    { "follows", ui_value_t::toggle, offsetof( review_line_t, m_follows ), 0 },
		    { "branch", ui_value_t::toggle, offsetof( review_line_t, m_branch ), 0 },
		    { "open", ui_value_t::toggle, offsetof( review_line_t, m_open ), 0 },
		    { "focused", ui_value_t::toggle, offsetof( review_line_t, m_focused ), 0 },
		    { "title", ui_value_t::text, offsetof( review_line_t, m_title ), sizeof( review_line_t::m_title ) },
		    { "main", ui_value_t::text, offsetof( review_line_t, m_main ), sizeof( review_line_t::m_main ) },
		    { "sub", ui_value_t::text, offsetof( review_line_t, m_sub ), sizeof( review_line_t::m_sub ) },
		    { "where", ui_value_t::text, offsetof( review_line_t, m_where ), sizeof( review_line_t::m_where ) },
		    { "count", ui_value_t::text, offsetof( review_line_t, m_count ), sizeof( review_line_t::m_count ) },
		};

		bool matches_query( const std::string& text, const std::string& query ) {
			return lowercase( text ).find( query ) != std::string::npos;
		}
	}

	SarImportScreen::SarImportScreen( ) : Screen{ "sar_import" } {
		needs< SarImport >( );
		after< menu::RunnerChecklist >( );
	}

	void SarImportScreen::install( ) {
		if( add_settings_row( ) )
			Screen::install( );
		else
			fail( "its row couldn't be added" );
	}

	bool SarImportScreen::add_settings_row( ) {
		const setting_info_t row =
		    settings::button_row( settings_row, livesplit_import::row_section, "SourceAutoRecord or srconfigs",
		                          "Binds, settings and split triggers. You see everything before it is applied." );

		if( find_or_add( config( ), row ) == invalid_setting )
			return false;

		// its buttons. Undo shows only while there is an import.
		settings::row_tool_t tool{ };
		tool.m_setting      = settings_row;
		tool.m_context      = &client( );
		tool.m_labels[ 0 ]  = "Import…";
		tool.m_labels[ 1 ]  = "Undo";
		tool.m_act          = component_callback< &SarImportScreen::row_action >;
		tool.m_second_shown = component_callback< &SarImport::imported >;
		tool.m_note         = component_callback< &SarImport::note >;

		get< settings::OpenSettings >( ).screen( ).set_row_tool( tool );
		return true;
	}

	void SarImportScreen::row_action( std::int32_t action ) {
		if( action == 0 )
			open( );
		else
			get< SarImport >( ).undo_import( );
	}

	void SarImportScreen::bind_values( model_binder_t& bind ) {
		// the rows in view, on the heap so the screen adds little to the client.
		m_rows.assign( row_capacity, review_line_t{ } );
		bind.list( "rows", row_fields, m_rows.data( ), m_row_count );
		bind.value( "total", m_row_total );
		bind.value( "first", m_first );
		bind.value( "capacity", m_capacity );
		bind.value( "jump_row", m_jump_row );
		bind.value( "serial", m_serial );
		bind.value( "nothing", m_nothing );
		bind.value( "about", m_about );
		bind.value( "about_line", m_about_line );

		// what is around the list.
		bind.value( "empty", m_empty );
		bind.value( "found", m_found );
		bind.value( "can_pick", m_can_pick );
		bind.value( "all_aliases", m_all_aliases );
		bind.value( "can_show_skipped", m_can_show_skipped );
		bind.value( "query", m_query );
		bind.value( "summary", m_summary );
		bind.value( "problem", m_problem );

		bind_events( bind );
	}

	void SarImportScreen::bind_events( model_binder_t& bind ) {
		bind.event< &SarImportScreen::scroll >( "scroll" );
		bind.event< &SarImportScreen::press_row >( "press" );
		bind.event< &SarImportScreen::fold_row >( "fold" );
		bind.event< &SarImportScreen::point >( "point" );
		bind.event< &SarImportScreen::show_skipped >( "show_skipped" );
		bind.event< &SarImportScreen::pick_aliases >( "aliases" );
		bind.event< &SarImportScreen::search >( "search" );
		bind.event< &SarImportScreen::search_key >( "search_key" );
		bind.event< &SarImportScreen::pick >( "pick" );
		bind.event< &SarImportScreen::apply >( "apply" );
		bind.event< &SarImportScreen::close >( "close" );
		bind.event< &SarImportScreen::key >( "key" );
	}

	void SarImportScreen::remove( ) {
		Screen::remove( );
		m_pick = { };
	}

	// a fresh review of the files as they are now.
	void SarImportScreen::prepare( bool again ) {
		if( again )
			return;

		m_files        = get< SarImport >( ).cfg_files( );
		m_problem[ 0 ] = '\0';
		m_query[ 0 ]   = '\0';
		m_cursor       = { };
		m_keyboard     = false;
		m_about_row    = -1;

		m_left_out.clear( );
		show_row( 0 );
		replan( );
	}

	void SarImportScreen::closing( ) {
		m_pick    = { };
		m_picking = false;
	}

	void SarImportScreen::toggle_file( std::int32_t index ) {
		if( index < 0 || static_cast< std::size_t >( index ) >= m_files.size( ) )
			return;

		// a file another runs goes with that one's switch.
		cfg_file_t& file = m_files[ static_cast< std::size_t >( index ) ];
		if( !file.m_parent.empty( ) )
			return;

		file.m_chosen = !file.m_chosen;
		replan( );
	}

	void SarImportScreen::add_file( const std::string& path ) {
		m_files = picked_files( get< SarImport >( ).cfg_folder( ), path, m_files );
		replan( );
	}

	void SarImportScreen::pick( ) {
		if( m_pick )
			return;

		m_pick    = os::pick_file( "Add a SAR config", "Config files", "cfg" );
		m_picking = true;
		publish_all( );
	}

	bool SarImportScreen::apply( ) {
		// what is chosen, applied.
		const plan_t plan = chosen( );
		if( plan.empty( ) )
			return false;

		applied_t   result;
		std::string error;

		if( !get< SarImport >( ).apply_import( plan, result, error ) ) {
			copy_text( m_problem, error.c_str( ) );
			publish_all( );

			return false;
		}

		// say what went in, and the first refusal.
		std::string text = "SAR setup imported: " + display::count_text( result.m_binds, "key bind", "key binds" ) + ", " +
		                   display::count_text( result.m_settings, "setting", "settings" ) + ", " +
		                   display::count_text( result.m_actions, "custom action", "custom actions" ) + ".";

		if( !result.m_failed.empty( ) )
			text += " " + display::count_text( result.m_failed.size( ), "change was", "changes were" ) +
			        " refused: " + result.m_failed[ 0 ];

		ui( ).toast( text.c_str( ), result.m_failed.empty( ) ? toast_t::success : toast_t::warning );
		close( );

		return true;
	}

	void SarImportScreen::toggle_line( section_t section, std::int32_t index ) {
		const std::size_t             section_index = static_cast< std::size_t >( section );
		const std::vector< entry_t >& entries       = m_entries[ section_index ];
		if( index < 0 || static_cast< std::size_t >( index ) >= entries.size( ) )
			return;

		m_cursor = { static_cast< std::int32_t >( section_index ), index };

		if( section == section_t::files ) {
			// a file another runs has no switch: its arrow folds it.
			if( m_files[ static_cast< std::size_t >( index ) ].m_parent.empty( ) )
				toggle_file( index );
			else
				fold_line( section, index );

			return;
		}

		// the switch leaves a change out or takes it back in.
		const entry_t& entry = entries[ static_cast< std::size_t >( index ) ];
		if( entry.m_id.empty( ) )
			return;

		// a key whose custom action is left out follows it.
		const std::vector< entry_t >& actions = this->entries( section_t::actions );
		if( entry.m_action >= 0 && m_left_out.count( actions[ static_cast< std::size_t >( entry.m_action ) ].m_id ) )
			return;

		if( !m_left_out.erase( entry.m_id ) )
			m_left_out.insert( entry.m_id );

		publish_all( );
	}

	void SarImportScreen::fold_section( section_t section ) {
		const std::size_t index = static_cast< std::size_t >( section );
		bool&             open  = searching( ) ? m_search_section_open[ index ] : m_section_open[ index ];
		open                    = !open;
		m_cursor                = { static_cast< std::int32_t >( index ), -1 };
		publish_all( );
	}

	bool SarImportScreen::folds( section_t section, std::int32_t line ) const noexcept {
		if( section != section_t::files || line < 0 )
			return false;

		const std::vector< entry_t >& files = m_entries[ 0 ];
		const std::size_t             file  = static_cast< std::size_t >( line );

		return file < files.size( ) && files[ file ].m_below > 0;
	}

	void SarImportScreen::fold_line( section_t section, std::int32_t index ) {
		if( !folds( section, index ) )
			return;

		const std::size_t file = static_cast< std::size_t >( index );

		if( searching( ) )
			m_search_file_open[ file ] = !m_search_file_open[ file ];
		else
			m_file_open[ m_files[ file ].m_name ] = !file_open( file );

		m_cursor = { 0, index };
		publish_all( );
	}

	void SarImportScreen::show_skipped( ) {
		// a search could hide them.
		if( searching( ) )
			search( "" );

		const std::size_t skipped = static_cast< std::size_t >( section_t::skipped );
		m_section_open[ skipped ] = true;
		m_cursor                  = { static_cast< std::int32_t >( skipped ), 0 };
		m_keyboard                = true;
		list_rows( );

		// the cursor's row, and as many after it as the list has room for.
		constexpr std::int32_t rows_after{ 6 };
		m_about_row = cursor_row( );
		show_row( std::min( m_about_row + rows_after, m_row_total - 1 ) );
		publish_all( );
	}

	void SarImportScreen::pick_aliases( bool all ) {
		if( all == m_all_aliases )
			return;

		m_all_aliases = all;
		replan( );
	}

	void SarImportScreen::search( const char* query ) {
		copy_text( m_query, query ? query : "" );
		run_search( );

		m_about_row = -1;
		show_row( 0 );
		publish_all( );
	}

	// -- the pointer --

	const SarImportScreen::place_t* SarImportScreen::place( std::int32_t row ) const noexcept {
		return row >= 0 && row < m_row_total ? &m_places[ static_cast< std::size_t >( row ) ] : nullptr;
	}

	void SarImportScreen::press_row( std::int32_t row ) {
		const place_t* at = place( row );
		if( !at || at->m_note >= 0 )
			return;

		if( at->m_line < 0 )
			fold_section( static_cast< section_t >( at->m_section ) );
		else
			toggle_line( static_cast< section_t >( at->m_section ), at->m_line );
	}

	void SarImportScreen::fold_row( std::int32_t row ) {
		const place_t* at = place( row );

		// only a file that runs others has an arrow of its own.
		if( at && folds( static_cast< section_t >( at->m_section ), at->m_line ) )
			fold_line( section_t::files, at->m_line );
		else
			press_row( row );
	}

	void SarImportScreen::point( std::int32_t row ) {
		if( row == m_about_row )
			return;

		m_about_row = row;
		write_about( );
		publish( );
	}

	// -- what it holds --

	std::size_t SarImportScreen::matches( section_t section ) const noexcept {
		std::size_t count = 0;

		for( const entry_t& entry : m_entries[ static_cast< std::size_t >( section ) ] )
			count += entry.m_match ? 1 : 0;

		return count;
	}

	void SarImportScreen::key( std::int32_t key ) {
		// the search field's keys are its own, but for Up, Down and Escape;
		// Escape there with text in it empties it first (find_field.h).
		const bool field = key == m_field_key;
		m_field_key      = -1;

		const bool leaves_field = key == ui_key::up || key == ui_key::down || key == ui_key::escape;

		if( field && !leaves_field )
			return;

		switch( key ) {
		case ui_key::enter:
		case ui_key::numpad_enter:
			apply( );
			break;
		case ui_key::escape:
			if( searching( ) )
				search( "" );
			else
				close( );

			break;
		case ui_key::up:
		case ui_key::down:
			move( key == ui_key::up ? -1 : 1 );
			break;
		case ui_key::home:
		case ui_key::end:
			move( key == ui_key::home ? -100000 : 100000 );
			break;
		case ui_key::a:
			pick_aliases( !m_all_aliases );
			break;
		case ui_key::space:
		case ui_key::left:
		case ui_key::right:
			act( key );
			break;
		default:
			break;
		}
	}

	void SarImportScreen::search_key( std::int32_t key ) {
		m_field_key = key;
	}

	void SarImportScreen::replan( ) {
		m_plan = get< SarImport >( ).cfg_plan( m_files, m_all_aliases );
		make_entries( );
		run_search( );
		publish_all( );
	}

	void SarImportScreen::run_search( ) {
		const std::string query = lowercase( trim( m_query ) );

		// which entries have the query in them.
		for( std::size_t section = 0; section < section_count; ++section ) {
			std::vector< entry_t >& entries = m_entries[ section ];
			std::size_t             hits    = 0;

			for( entry_t& entry : entries ) {
				entry.m_match = query.empty( ) || matches_query( entry.m_title, query ) ||
				                matches_query( entry.m_main, query ) || matches_query( entry.m_sub, query ) ||
				                matches_query( entry.m_where, query );
				entry.m_inside = entry.m_match;
				hits += entry.m_match ? 1 : 0;
			}

			m_search_section_open[ section ] = hits > 0;
		}

		open_to_matches( );
	}

	// a file holding a match shows, and opens to it.
	void SarImportScreen::open_to_matches( ) {
		std::vector< entry_t >& files = m_entries[ static_cast< std::size_t >( section_t::files ) ];
		m_search_file_open.assign( files.size( ), false );

		for( std::size_t index = files.size( ); index-- > 0; ) {
			if( files[ index ].m_parent < 0 || !files[ index ].m_inside )
				continue;

			const auto parent            = static_cast< std::size_t >( files[ index ].m_parent );
			files[ parent ].m_inside     = true;
			m_search_file_open[ parent ] = true;
		}
	}

	bool SarImportScreen::section_open( std::size_t section ) const noexcept {
		return searching( ) ? m_search_section_open[ section ] : m_section_open[ section ];
	}

	bool SarImportScreen::file_open( std::size_t index ) const {
		if( searching( ) )
			return index < m_search_file_open.size( ) && m_search_file_open[ index ];

		const auto chosen = m_file_open.find( m_files[ index ].m_name );
		return chosen != m_file_open.end( ) ? chosen->second : m_entries[ 0 ][ index ].m_depth == 0;
	}

	bool SarImportScreen::line_shown( std::size_t section, std::size_t index ) const {
		const std::vector< entry_t >& entries = m_entries[ section ];
		if( index >= entries.size( ) || !entries[ index ].m_inside )
			return false;

		for( std::int32_t above = entries[ index ].m_parent; above >= 0;
		     above              = entries[ static_cast< std::size_t >( above ) ].m_parent ) {
			if( !file_open( static_cast< std::size_t >( above ) ) )
				return false;
		}

		return true;
	}

	// the cursor's row, or its section's heading when its line went away (folded, searched out); -1 without either.
	std::int32_t SarImportScreen::cursor_row( ) const noexcept {
		std::int32_t at = -1;

		for( std::int32_t row = 0; row < m_row_total; ++row ) {
			const place_t& shown = m_places[ static_cast< std::size_t >( row ) ];
			if( shown.m_section != m_cursor.m_section || shown.m_note >= 0 )
				continue;

			if( shown.m_line < 0 || shown.m_line == m_cursor.m_line )
				at = row;
		}

		return at;
	}

	void SarImportScreen::move( std::int32_t step ) {
		if( m_places.empty( ) )
			return;

		std::int32_t at = std::max( 0, cursor_row( ) );

		// the first press shows where the keyboard is, the others step from there, over the notes.
		const std::int32_t way  = step < 0 ? -1 : 1;
		std::int32_t       left = m_keyboard ? std::abs( step ) : 0;
		m_keyboard              = true;

		for( std::int32_t row = at + way; left > 0 && place( row ); row += way ) {
			if( place( row )->m_note >= 0 )
				continue;

			at = row;
			--left;
		}

		m_cursor    = *place( at );
		m_about_row = at;
		show_row( at );
		publish_all( );
	}

	void SarImportScreen::act( std::int32_t key ) {
		if( !m_keyboard ) {
			m_keyboard = true;
			publish_all( );

			return;
		}

		// what the cursor is on, and whether it is open.
		const section_t section = static_cast< section_t >( m_cursor.m_section );
		const bool      heading = m_cursor.m_line < 0;
		bool            open    = heading && section_open( static_cast< std::size_t >( m_cursor.m_section ) );

		const bool branch = folds( section, m_cursor.m_line );
		if( branch )
			open = file_open( static_cast< std::size_t >( m_cursor.m_line ) );

		// Space switches a line and folds a heading; Left and Right fold.
		if( key == ui_key::space && !heading ) {
			toggle_line( section, m_cursor.m_line );
			return;
		}

		if( !heading && !branch )
			return;

		// it is folded or open that way already.
		if( ( key == ui_key::left && !open ) || ( key == ui_key::right && open ) )
			return;

		if( heading )
			fold_section( section );
		else
			fold_line( section, m_cursor.m_line );
	}

	void SarImportScreen::frame( const frame_event_t& ) {
		if( !m_pick || m_pick->m_status.load( ) == os::pick_status_t::waiting )
			return;

		// the pick has ended: take the file or say why not.
		const std::shared_ptr< const os::file_pick_t > pick = std::move( m_pick );
		m_picking                                           = false;
		m_problem[ 0 ]                                      = '\0';

		if( pick->m_status == os::pick_status_t::picked ) {
			add_file( pick->m_path );
			return;
		}

		if( pick->m_status == os::pick_status_t::unavailable )
			copy_text( m_problem, "The file picker couldn't open: " + pick->m_problem );

		publish_all( );
	}
}

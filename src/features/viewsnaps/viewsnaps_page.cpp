#include "viewsnaps_page.h"

#include "callback.h"
#include "screen_input.h"
#include "text.h"
#include "ui_bind.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

namespace p2sr::viewsnaps {
	namespace {
		// the row fields RML binds: {{ route.title }}, route.yours and so on.
		const ui_field_t row_fields[]{
		    { "index", ui_value_t::integer, offsetof( page_row_t, m_index ), 0 },
		    { "yours", ui_value_t::toggle, offsetof( page_row_t, m_yours ), 0 },
		    { "used", ui_value_t::toggle, offsetof( page_row_t, m_used ), 0 },
		    { "can_use", ui_value_t::toggle, offsetof( page_row_t, m_can_use ), 0 },
		    { "replaced", ui_value_t::toggle, offsetof( page_row_t, m_replaced ), 0 },
		    { "current", ui_value_t::toggle, offsetof( page_row_t, m_current ), 0 },
		    { "loaded", ui_value_t::toggle, offsetof( page_row_t, m_loaded ), 0 },
		    { "first", ui_value_t::toggle, offsetof( page_row_t, m_first ), 0 },
		    { "first_base", ui_value_t::toggle, offsetof( page_row_t, m_first_base ), 0 },
		    { "map", ui_value_t::text, offsetof( page_row_t, m_map ), sizeof( page_row_t::m_map ) },
		    { "title", ui_value_t::text, offsetof( page_row_t, m_title ), sizeof( page_row_t::m_title ) },
		    { "name", ui_value_t::text, offsetof( page_row_t, m_name ), sizeof( page_row_t::m_name ) },
		    { "state", ui_value_t::text, offsetof( page_row_t, m_state ), sizeof( page_row_t::m_state ) },
		    { "detail", ui_value_t::text, offsetof( page_row_t, m_detail ), sizeof( page_row_t::m_detail ) },
		    { "revert", ui_value_t::text, offsetof( page_row_t, m_revert ), sizeof( page_row_t::m_revert ) },
		    { "confirm", ui_value_t::text, offsetof( page_row_t, m_confirm ), sizeof( page_row_t::m_confirm ) },
		};

		bool has_map( const std::vector< route_file_t >& files, const std::string& map ) {
			return std::any_of( files.begin( ), files.end( ),
			                    [ & ]( const route_file_t& file ) { return file.m_map == map; } );
		}

		// a route's own name beside its map's: nothing for one the base set names after its map, or for
		// the player's copy of such a route.
		std::string own_name( const snap_route_t& route, const std::string& map,
		                      const std::vector< route_file_t >& base_files ) {
			if( !route.m_variant.empty( ) )
				return route_label( route );

			if( route.m_builtin )
				return { };

			for( const route_file_t& file : base_files ) {
				if( file.m_map != map )
					continue;

				for( const snap_route_t& base : file.m_routes ) {
					if( base.m_name == route.m_name )
						return { };
				}
			}

			return route_label( route );
		}

		// a whole non-negative number from an event's first argument.
		bool argument_index( const char* const* arguments, std::size_t count, std::size_t& index ) noexcept {
			std::int32_t value{ -1 };
			if( !argument_number( arguments, count, value ) || value < 0 )
				return false;

			index = static_cast< std::size_t >( value );
			return true;
		}

		// what the page lists: every map's routes, the picks and the map loaded now.
		struct page_routes_t {
			const std::vector< route_file_t >& m_yours;
			const std::vector< route_file_t >& m_base;
			const std::string&                 m_picks;
			const char*                        m_current_map;
		};

		// "Orange · 3 snaps": the place tells routes of one name apart.
		void write_detail( const snap_route_t& route, bool replaced, page_row_t& row ) {
			settings::place_t place = route.m_places;
			place.m_maps.clear( );

			std::string where;
			if( !place.empty( ) )
				where = settings::place_label( place ) + " \xC2\xB7 ";

			const std::size_t snaps = route.m_steps.size( );
			std::snprintf( row.m_detail, sizeof( row.m_detail ), "%s%zu %s%s", where.c_str( ), snaps,
			               snaps == 1 ? "snap" : "snaps",
			               replaced ? " \xC2\xB7 replaced by your routes for this map" : "" );
		}

		// a row for each route of one map's file, the player's or the base set's.
		void add_rows( const route_file_t& file, bool yours, const page_routes_t& all,
		               std::vector< page_row_t >& rows ) {
			// what holds for the whole map.
			const std::string used     = used_pick( file.m_routes, picks_get( all.m_picks, file.m_map ) );
			const bool        replaced = !yours && has_map( all.m_yours, file.m_map );
			const bool        has_base = has_map( all.m_base, file.m_map );
			const bool        current  = all.m_current_map && all.m_current_map[ 0 ] && file.m_map == all.m_current_map;
			const std::string title    = settings::map_label( file.m_map );

			for( std::size_t at = 0; at < file.m_routes.size( ) && rows.size( ) < ViewsnapsPage::max_rows; ++at ) {
				const snap_route_t& route = file.m_routes[ at ];
				page_row_t          row{ };
				row.m_route    = static_cast< std::int32_t >( at );
				row.m_yours    = yours;
				row.m_replaced = replaced;
				row.m_first    = at == 0;
				row.m_current  = current;

				// does the map arm it?
				row.m_used    = !replaced && pick_matches( route, used );
				row.m_can_use = !replaced && !row.m_used;
				row.m_loaded  = current && row.m_used;

				// its texts.
				copy_text( row.m_map, file.m_map );
				copy_text( row.m_title, title );
				copy_text( row.m_name, own_name( route, file.m_map, all.m_base ) );
				copy_text( row.m_state, yours ? "Your route" : "Base route" );
				copy_text( row.m_revert, has_base ? "Revert to base" : "Delete" );
				copy_text( row.m_confirm, has_base ? "Go back to the base routes? Your file for this map is deleted."
				                                   : "Delete your routes? This map has no base routes to go back to." );
				write_detail( route, replaced, row );
				rows.push_back( row );
			}
		}
	}

	std::vector< page_row_t > list_rows( const std::vector< route_file_t >& yours,
	                                     const std::vector< route_file_t >& base, const std::string& picks,
	                                     const char* current_map ) {
		const page_routes_t       all{ yours, base, picks, current_map };
		std::vector< page_row_t > rows;

		// the player's routes first, then the base set's.
		for( const route_file_t& file : yours )
			add_rows( file, true, all, rows );

		const std::size_t own = rows.size( );

		for( const route_file_t& file : base )
			add_rows( file, false, all, rows );

		for( std::size_t index = 0; index < rows.size( ); ++index )
			rows[ index ].m_index = static_cast< std::int32_t >( index );

		if( own < rows.size( ) )
			rows[ own ].m_first_base = true;

		return rows;
	}

	ViewsnapsPage::~ViewsnapsPage( ) {
		remove( );
	}

	// -- set-up --

	bool ViewsnapsPage::install( const page_sources_t& sources ) {
		if( m_model != invalid_model )
			return true;

		if( !sources.m_ui || !sources.m_config || !sources.m_viewsnaps )
			return false;

		// the folders' names are kept past this call.
		m_sources               = sources;
		m_base_folder           = sources.m_base_folder ? sources.m_base_folder : "";
		m_user_folder           = sources.m_user_folder ? sources.m_user_folder : "";
		m_sources.m_base_folder = m_base_folder.c_str( );
		m_sources.m_user_folder = m_user_folder.c_str( );
		m_rows.assign( max_rows, page_row_t{ } );

		Ui& ui  = *sources.m_ui;
		m_model = ui.create_model( model_name );
		if( m_model == invalid_model )
			return false;

		const bool bound = bind_model( );

		// another map loaded moves the mark on the current one.
		if( sources.m_events )
			m_listening = sources.m_events->add_listener< map_loaded_event_t >(
			    member_callback< &ViewsnapsPage::map_loaded >, this );

		return bound && ui.add_screen( screen_id, document );
	}

	bool ViewsnapsPage::bind_model( ) {
		model_binder_t bind{ *m_sources.m_ui, m_model, this };
		bind.list( "routes", row_fields, m_rows.data( ), m_count );
		bind.value( "status", m_status );
		bind.value( "notice", m_notice );
		bind.value( "confirm", m_confirm );
		bind.value( "yours", m_yours );

		bind.event( "use", member_callback< &ViewsnapsPage::use_pressed > );
		bind.event( "revert", member_callback< &ViewsnapsPage::revert_pressed > );
		bind.event< &ViewsnapsPage::cancel_revert >( "cancel" );
		bind.event( "edit", member_callback< &ViewsnapsPage::edit_pressed > );
		bind.event< &ViewsnapsPage::edit_loaded >( "make" );
		bind.event< &ViewsnapsPage::opened >( "opened" );
		bind.event( "key", member_callback< &ViewsnapsPage::key_pressed > );
		bind.event< &ViewsnapsPage::close >( "close" );

		if( m_sources.m_settings )
			bind.also( add_to_settings( *m_sources.m_settings ) );

		return bind.m_bound;
	}

	// the page sits in Settings' navigation and search, which its document shows too.
	bool ViewsnapsPage::add_to_settings( settings::SettingsScreen& settings ) {
		if( !settings.bind_navigation( m_model ) || !settings.add_page( page_id, "Viewsnaps", screen_id ) ||
		    !settings.set_page_sections( page_id, section_count ) )
			return false;

		settings::search_source_t search{ };
		search.m_entries = &search_entries;
		search.m_show    = &show_search_entry;
		search.m_context = this;

		return settings.add_search_source( page_id, search );
	}

	void ViewsnapsPage::search_entries( void* context, settings::search_add_fn_t add, void* sink ) {
		const auto& page = *static_cast< const ViewsnapsPage* >( context );
		page.m_sources.m_settings->page_entries( page_id, add, sink );
	}

	bool ViewsnapsPage::show_search_entry( void* context, std::int32_t, std::int32_t item ) {
		const auto&               page     = *static_cast< const ViewsnapsPage* >( context );
		settings::SettingsScreen& settings = *page.m_sources.m_settings;

		for( std::size_t index = 0; index < settings.page_count( ); ++index ) {
			if( std::strcmp( settings.pages( )[ index ].m_id, page_id ) != 0 )
				continue;

			// open this page, unless it is up already, then mark the row found.
			if( !page.m_sources.m_ui->showing( screen_id ) && !settings.show( static_cast< std::int32_t >( index ) ) )
				return false;

			settings.highlight_page_row( static_cast< setting_id_t >( item ) );
			return true;
		}

		return false;
	}

	void ViewsnapsPage::remove( ) {
		if( m_listening )
			m_sources.m_events->remove_listener< map_loaded_event_t >( member_callback< &ViewsnapsPage::map_loaded >,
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

	void ViewsnapsPage::opened( ) {
		m_notice[ 0 ] = '\0';
		refresh( );

		if( m_sources.m_settings )
			m_sources.m_settings->show_page_rows( page_id, nullptr, 0 );
	}

	void ViewsnapsPage::map_loaded( const map_loaded_event_t& ) {
		if( m_model != invalid_model && m_sources.m_ui->showing( screen_id ) )
			refresh( );
	}

	void ViewsnapsPage::refresh( ) {
		if( m_model == invalid_model )
			return;

		// read the files, and what each map arms.
		const std::vector< route_file_t > yours    = read_route_files( m_user_folder, false );
		const std::vector< route_file_t > base     = read_route_files( m_base_folder, true );
		const setting_id_t                picks_id = m_sources.m_viewsnaps->picks_id( );
		const std::string picks = picks_id != invalid_setting ? m_sources.m_config->text( picks_id ) : "";
		const char*       map   = m_sources.m_state ? m_sources.m_state->m_map : "";

		// put them in the table the page shows.
		const std::vector< page_row_t > rows = list_rows( yours, base, picks, map );
		m_count                              = std::min( rows.size( ), m_rows.size( ) );
		std::copy( rows.begin( ), rows.begin( ) + static_cast< std::ptrdiff_t >( m_count ), m_rows.begin( ) );

		// a question being asked stays while its row is still there (the page's own show reads again).
		if( m_confirm >= 0 && !revertible( static_cast< std::size_t >( m_confirm ) ) )
			m_confirm = -1;

		// "12 routes, 3 of yours".
		m_yours = static_cast< std::int32_t >(
		    std::count_if( rows.begin( ), rows.end( ), []( const page_row_t& row ) { return row.m_yours; } ) );

		if( rows.empty( ) )
			copy_text( m_status, "No routes yet" );
		else
			std::snprintf( m_status, sizeof( m_status ), "%zu routes, %d of yours", rows.size( ), m_yours );

		m_sources.m_ui->dirty_all( m_model );
	}

	// -- Use --

	void ViewsnapsPage::use_pressed( const char* const* arguments, std::size_t count ) {
		std::size_t index{ };
		if( argument_index( arguments, count, index ) )
			use( index );
	}

	bool ViewsnapsPage::use( std::size_t index ) {
		if( index >= m_count || !m_rows[ index ].m_can_use )
			return false;

		// read the row's file again.
		const page_row_t& row   = m_rows[ index ];
		const std::string map   = row.m_map;
		const auto        files = read_route_files( row.m_yours ? m_user_folder : m_base_folder, !row.m_yours );

		const auto file = std::find_if( files.begin( ), files.end( ),
		                                [ & ]( const route_file_t& each ) { return each.m_map == map; } );
		if( file == files.end( ) )
			return false;

		// the route is found by its place, since routes of one map often share a name.
		const auto place = static_cast< std::size_t >( row.m_route );
		if( place >= file->m_routes.size( ) || !m_sources.m_viewsnaps->pick_map( map, file->m_routes[ place ] ) )
			return false;

		if( row.m_name[ 0 ] )
			std::snprintf( m_notice, sizeof( m_notice ), "%s arms %s now.", row.m_title, row.m_name );
		else
			std::snprintf( m_notice, sizeof( m_notice ), "%s arms this route now.", row.m_title );

		refresh( );
		return true;
	}

	// -- Revert to base --

	// the first press asks, the confirm's button reverts.
	void ViewsnapsPage::revert_pressed( const char* const* arguments, std::size_t count ) {
		std::size_t index{ };
		if( !argument_index( arguments, count, index ) )
			return;

		if( m_confirm == static_cast< std::int32_t >( index ) )
			revert( index );
		else
			ask_revert( index );
	}

	bool ViewsnapsPage::revertible( std::size_t index ) const noexcept {
		return index < m_count && m_rows[ index ].m_yours && m_rows[ index ].m_first;
	}

	bool ViewsnapsPage::ask_revert( std::size_t index ) {
		if( !revertible( index ) )
			return false;

		m_confirm = static_cast< std::int32_t >( index );
		m_sources.m_ui->dirty( m_model, "confirm" );

		return true;
	}

	void ViewsnapsPage::cancel_revert( ) {
		m_confirm = -1;

		if( m_model != invalid_model )
			m_sources.m_ui->dirty( m_model, "confirm" );
	}

	bool ViewsnapsPage::revert( std::size_t index ) {
		if( !revertible( index ) )
			return false;

		const page_row_t& row = m_rows[ index ];
		m_confirm             = -1;

		const bool reverted = m_sources.m_viewsnaps->reset_to_base( row.m_map );
		if( reverted )
			std::snprintf( m_notice, sizeof( m_notice ), "%s uses the base routes again; your file was deleted.",
			               row.m_title );
		else
			std::snprintf( m_notice, sizeof( m_notice ), "Your routes for %s couldn't be deleted.", row.m_title );

		refresh( );
		return reverted;
	}

	// -- Edit --

	void ViewsnapsPage::edit_pressed( const char* const* arguments, std::size_t count ) {
		std::size_t index{ };
		if( argument_index( arguments, count, index ) )
			edit( index );
	}

	bool ViewsnapsPage::edit( std::size_t index ) {
		if( index >= m_count )
			return false;

		if( !m_rows[ index ].m_current ) {
			std::snprintf( m_notice, sizeof( m_notice ),
			               "The route editor works in the map you are playing: load %s, then press Edit.",
			               m_rows[ index ].m_title );
			m_sources.m_ui->dirty( m_model, "notice" );

			return false;
		}

		return edit_loaded( );
	}

	bool ViewsnapsPage::edit_loaded( ) {
		return m_sources.m_edit && m_sources.m_edit( m_sources.m_context );
	}

	// -- keys --

	void ViewsnapsPage::key_pressed( const char* const* arguments, std::size_t count ) {
		std::int32_t pressed{ };
		std::int32_t shift{ };
		argument_number( arguments, count, shift, 1 );

		if( argument_number( arguments, count, pressed ) )
			key( pressed, shift != 0 );
	}

	void ViewsnapsPage::key( std::int32_t key, bool shift ) {
		if( key == ui_key::escape ) {
			go_back( );
			return;
		}

		settings::SettingsScreen* settings = m_sources.m_settings;

		if( !settings || m_model == invalid_model )
			return;

		switch( key ) {
		case ui_key::up:
		case ui_key::down:
			settings->move_page_focus( key == ui_key::up ? -1 : 1 );
			return;
		case ui_key::home:
		case ui_key::end:
			settings->page_focus_edge( key == ui_key::home ? -1 : 1 );
			return;
		case ui_key::page_up:
		case ui_key::page_down:
			turn_section( key == ui_key::page_up ? -1 : 1 );
			return;
		default:
			break;
		}

		// the focused row's own keys.
		if( settings->page_row_key( key, shift ) )
			return;

		// a row's key with none focused yet takes the first row.
		switch( key ) {
		case ui_key::left:
		case ui_key::right:
		case ui_key::enter:
		case ui_key::numpad_enter:
		case ui_key::space:
			settings->page_focus_edge( -1 );
			break;
		default:
			break;
		}
	}

	// Escape closes what is open on the page, else the page.
	void ViewsnapsPage::go_back( ) {
		settings::SettingsScreen* settings = m_sources.m_settings;

		if( m_confirm >= 0 )
			cancel_revert( );
		else if( settings && settings->values( ).showing( ) )
			settings->values( ).close( );
		else if( settings && settings->places( ).showing( ) )
			settings->places( ).close( );
		else
			close( );
	}

	// the other sub-section scrolls into view, then the pages around, as on Settings' list.
	void ViewsnapsPage::turn_section( std::int32_t direction ) {
		settings::SettingsScreen& settings = *m_sources.m_settings;

		const std::int32_t next = settings.subsection( m_model ) + direction;
		if( next >= 0 && next < section_count )
			settings.set_subsection( m_model, next );
		else
			settings.turn_from( page_id, direction );
	}

	bool ViewsnapsPage::open( ) {
		return m_model != invalid_model && m_sources.m_ui->open( screen_id );
	}

	void ViewsnapsPage::close( ) {
		if( m_model != invalid_model )
			m_sources.m_ui->close( screen_id );
	}
}

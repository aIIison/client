#include "viewsnaps_page.h"

#include "screen_input.h"
#include "text.h"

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

		// a route's own name beside its map's: route_label, but nothing for a
		// route without a variant that the base set names after its map (its
		// own, or the player's copy of one).
		std::string own_name( const snap_route_t& route, const std::string& map,
		                      const std::vector< route_file_t >& base_files ) {
			if( !route.m_variant.empty( ) )
				return route_label( route );
			if( route.m_builtin )
				return { };
			for( const route_file_t& file : base_files ) {
				if( file.m_map == map &&
				    std::any_of( file.m_routes.begin( ), file.m_routes.end( ),
				                 [ & ]( const snap_route_t& base ) { return base.m_name == route.m_name; } ) )
					return { };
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

		void add_rows( const std::vector< route_file_t >& files, bool yours,
		               const std::vector< route_file_t >& yours_files, const std::vector< route_file_t >& base_files,
		               const std::string& picks, const char* current_map, std::vector< page_row_t >& rows ) {
			for( const route_file_t& file : files ) {
				const std::string used     = used_pick( file.m_routes, picks_get( picks, file.m_map ) );
				const bool        replaced = !yours && has_map( yours_files, file.m_map );
				const bool        has_base = has_map( base_files, file.m_map );
				const std::string title    = settings::map_label( file.m_map );
				for( std::size_t at = 0; at < file.m_routes.size( ) && rows.size( ) < ViewsnapsPage::max_rows; ++at ) {
					const snap_route_t& route = file.m_routes[ at ];
					page_row_t          row{ };
					row.m_route    = static_cast< std::int32_t >( at );
					row.m_yours    = yours;
					row.m_replaced = replaced;
					row.m_first    = at == 0;
					row.m_current  = current_map && current_map[ 0 ] && file.m_map == current_map;
					row.m_used     = !replaced && pick_matches( route, used );
					row.m_can_use  = !replaced && !row.m_used;
					// Loaded now: what In use marks, on the map loaded now.
					row.m_loaded = row.m_current && row.m_used;
					copy_text( row.m_map, file.m_map.c_str( ) );
					copy_text( row.m_title, title.c_str( ) );
					copy_text( row.m_name, own_name( route, file.m_map, base_files ).c_str( ) );
					copy_text( row.m_state, yours ? "Your route" : "Base route" );
					copy_text( row.m_revert, has_base ? "Revert to base" : "Delete" );
					copy_text( row.m_confirm, has_base
					                              ? "Go back to the base routes? Your file for this map is deleted."
					                              : "Delete your routes? This map has no base routes to go back to." );
					// the place tells routes of one name apart ("Orange", "Challenge mode").
					settings::place_t place = route.m_places;
					place.m_maps.clear( );
					const std::string where = place.empty( ) ? std::string{ }
					                                         : settings::place_label( place ) + " \xC2\xB7 ";
					std::snprintf( row.m_detail, sizeof( row.m_detail ), "%s%zu %s%s", where.c_str( ),
					               route.m_steps.size( ), route.m_steps.size( ) == 1 ? "snap" : "snaps",
					               replaced ? " \xC2\xB7 replaced by your routes for this map" : "" );
					rows.push_back( row );
				}
			}
		}
	}

	std::vector< page_row_t > list_rows( const std::vector< route_file_t >& yours,
	                                     const std::vector< route_file_t >& base, const std::string& picks,
	                                     const char* current_map ) {
		std::vector< page_row_t > rows;
		add_rows( yours, true, yours, base, picks, current_map, rows );
		const std::size_t own = rows.size( );
		add_rows( base, false, yours, base, picks, current_map, rows );
		for( std::size_t index = 0; index < rows.size( ); ++index )
			rows[ index ].m_index = static_cast< std::int32_t >( index );
		if( own < rows.size( ) )
			rows[ own ].m_first_base = true;
		return rows;
	}

	ViewsnapsPage::~ViewsnapsPage( ) {
		remove( );
	}

	void ViewsnapsPage::on_map_loaded( void* context, const map_loaded_event_t& ) {
		auto& page = *static_cast< ViewsnapsPage* >( context );
		if( page.m_model != invalid_model && page.m_sources.m_ui->showing( screen_id ) )
			page.refresh( );
	}

	bool ViewsnapsPage::install( const page_sources_t& sources ) {
		if( m_model != invalid_model )
			return true;
		if( !sources.m_ui || !sources.m_config || !sources.m_viewsnaps )
			return false;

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

		bool bound = ui.bind_list( m_model, "routes", row_fields, sizeof( row_fields ) / sizeof( row_fields[ 0 ] ),
		                           m_rows.data( ), sizeof( page_row_t ), &m_count ) &&
		             ui.bind_text( m_model, "status", m_status, sizeof( m_status ) ) &&
		             ui.bind_text( m_model, "notice", m_notice, sizeof( m_notice ) ) &&
		             ui.bind_integer( m_model, "confirm", &m_confirm ) && ui.bind_integer( m_model, "yours", &m_yours );

		const auto event = [ this, &ui, &bound ]( const char* name, ui_event_fn_t callback ) {
			bound = bound && ui.bind_event( m_model, name, callback, this );
		};
		event( "use", []( void* context, const char* const* arguments, std::size_t count ) {
			std::size_t index{ };
			if( argument_index( arguments, count, index ) )
				static_cast< ViewsnapsPage* >( context )->use( index );
		} );
		// the first press asks, the confirm's button reverts.
		event( "revert", []( void* context, const char* const* arguments, std::size_t count ) {
			auto&       page = *static_cast< ViewsnapsPage* >( context );
			std::size_t index{ };
			if( !argument_index( arguments, count, index ) )
				return;

			if( page.m_confirm == static_cast< std::int32_t >( index ) )
				page.revert( index );
			else
				page.ask_revert( index );
		} );
		event( "cancel", []( void* context, const char* const*, std::size_t ) {
			static_cast< ViewsnapsPage* >( context )->cancel_revert( );
		} );
		event( "edit", []( void* context, const char* const* arguments, std::size_t count ) {
			std::size_t index{ };
			if( argument_index( arguments, count, index ) )
				static_cast< ViewsnapsPage* >( context )->edit( index );
		} );
		event( "make", []( void* context, const char* const*, std::size_t ) {
			static_cast< ViewsnapsPage* >( context )->edit_loaded( );
		} );
		event( "opened", []( void* context, const char* const*, std::size_t ) {
			static_cast< ViewsnapsPage* >( context )->opened( );
		} );
		event( "key", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t key{ };
			std::int32_t shift{ };
			argument_number( arguments, count, shift, 1 );
			if( argument_number( arguments, count, key ) )
				static_cast< ViewsnapsPage* >( context )->key( key, shift != 0 );
		} );
		event( "close", []( void* context, const char* const*, std::size_t ) {
			static_cast< ViewsnapsPage* >( context )->close( );
		} );

		// the page sits in Settings' navigation and search, which its document shows too.
		if( settings::SettingsScreen* settings = sources.m_settings ) {
			bound = bound && settings->bind_navigation( m_model ) &&
			        settings->add_page( page_id, "Viewsnaps", screen_id ) &&
			        settings->set_page_sections( page_id, section_count );

			settings::search_source_t search{ };
			search.m_entries = []( void* context, settings::search_add_fn_t add, void* sink ) {
				struct settings_sink_t {
					settings::search_add_fn_t m_add;
					void*                     m_sink;
				} rows{ add, sink };
				static_cast< ViewsnapsPage* >( context )->m_sources.m_settings->page_entries(
				    page_id,
				    []( void* context, const settings::search_entry_t& entry ) {
					    const auto& to = *static_cast< settings_sink_t* >( context );
					    to.m_add( to.m_sink, entry );
				    },
				    &rows );
			};
			search.m_show = []( void* context, std::int32_t, std::int32_t item ) {
				auto& page = *static_cast< ViewsnapsPage* >( context );
				for( std::size_t index = 0; index < page.m_sources.m_settings->page_count( ); ++index ) {
					if( std::strcmp( page.m_sources.m_settings->pages( )[ index ].m_id, page_id ) != 0 )
						continue;

					if( !page.m_sources.m_ui->showing( screen_id ) &&
					    !page.m_sources.m_settings->show( static_cast< std::int32_t >( index ) ) )
						return false;
					page.m_sources.m_settings->highlight_page_row( static_cast< setting_id_t >( item ) );
					return true;
				}
				return false;
			};
			search.m_context = this;
			bound            = bound && settings->add_search_source( page_id, search );
		}
		if( sources.m_events )
			m_listening = sources.m_events->add_listener< map_loaded_event_t >( &on_map_loaded, this );

		bound = bound && ui.add_screen( screen_id, document );
		return bound;
	}

	void ViewsnapsPage::remove( ) {
		if( m_listening )
			m_sources.m_events->remove_listener< map_loaded_event_t >( &on_map_loaded, this );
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

	void ViewsnapsPage::refresh( ) {
		if( m_model == invalid_model )
			return;

		const std::vector< route_file_t > yours = read_route_files( m_user_folder, false );
		const std::vector< route_file_t > base  = read_route_files( m_base_folder, true );
		const setting_id_t                picks = m_sources.m_viewsnaps->picks_id( );
		const std::vector< page_row_t >   rows =
		    list_rows( yours, base, picks != invalid_setting ? m_sources.m_config->text( picks ) : "",
		               m_sources.m_state ? m_sources.m_state->m_map : "" );

		// a question being asked stays while the same row is still there (the page's own show reads again).
		const std::int32_t asking = m_confirm;
		m_count                   = std::min( rows.size( ), m_rows.size( ) );
		m_confirm                 = -1;
		std::copy( rows.begin( ), rows.begin( ) + static_cast< std::ptrdiff_t >( m_count ), m_rows.begin( ) );
		if( asking >= 0 && static_cast< std::size_t >( asking ) < m_count &&
		    m_rows[ static_cast< std::size_t >( asking ) ].m_yours &&
		    m_rows[ static_cast< std::size_t >( asking ) ].m_first )
			m_confirm = asking;
		m_yours = static_cast< std::int32_t >(
		    std::count_if( rows.begin( ), rows.end( ), []( const page_row_t& row ) { return row.m_yours; } ) );
		if( rows.empty( ) )
			copy_text( m_status, "No routes yet" );
		else
			std::snprintf( m_status, sizeof( m_status ), "%zu routes, %d of yours", rows.size( ), m_yours );

		m_sources.m_ui->dirty_all( m_model );
	}

	bool ViewsnapsPage::use( std::size_t index ) {
		if( index >= m_count || !m_rows[ index ].m_can_use )
			return false;

		// the route at the row's place in its map's set is picked (routes of one map
		// often share a name); its key is the same one the editor writes.
		const page_row_t& row   = m_rows[ index ];
		const std::string map   = row.m_map;
		const auto        files = read_route_files( row.m_yours ? m_user_folder : m_base_folder, !row.m_yours );
		const auto        file  = std::find_if( files.begin( ), files.end( ),
		                                        [ & ]( const route_file_t& each ) { return each.m_map == map; } );
		if( file == files.end( ) || row.m_route < 0 ||
		    static_cast< std::size_t >( row.m_route ) >= file->m_routes.size( ) ||
		    !m_sources.m_viewsnaps->pick_map( map, file->m_routes[ static_cast< std::size_t >( row.m_route ) ] ) )
			return false;

		if( row.m_name[ 0 ] )
			std::snprintf( m_notice, sizeof( m_notice ), "%s arms %s now.", row.m_title, row.m_name );
		else
			std::snprintf( m_notice, sizeof( m_notice ), "%s arms this route now.", row.m_title );
		refresh( );
		return true;
	}

	bool ViewsnapsPage::ask_revert( std::size_t index ) {
		if( index >= m_count || !m_rows[ index ].m_yours || !m_rows[ index ].m_first )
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
		if( index >= m_count || !m_rows[ index ].m_yours || !m_rows[ index ].m_first )
			return false;

		const page_row_t& row = m_rows[ index ];
		m_confirm             = -1;
		const bool reverted   = m_sources.m_viewsnaps->reset_to_base( row.m_map );
		if( reverted )
			std::snprintf( m_notice, sizeof( m_notice ), "%s uses the base routes again; your file was deleted.",
			               row.m_title );
		else
			std::snprintf( m_notice, sizeof( m_notice ), "Your routes for %s couldn't be deleted.", row.m_title );
		refresh( );
		return reverted;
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

	void ViewsnapsPage::opened( ) {
		m_notice[ 0 ] = '\0';
		refresh( );
		if( m_sources.m_settings )
			m_sources.m_settings->show_page_rows( page_id, nullptr, 0 );
	}

	void ViewsnapsPage::key( std::int32_t key, bool shift ) {
		settings::SettingsScreen* settings = m_sources.m_settings;
		if( key == ui_key::escape ) {
			if( m_confirm >= 0 )
				cancel_revert( );
			else if( settings && settings->values( ).showing( ) )
				settings->values( ).close( );
			else if( settings && settings->places( ).showing( ) )
				settings->places( ).close( );
			else
				close( );
			return;
		}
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
		case ui_key::page_down: {
			// the other sub-section scrolls into view, then the pages around, as on Settings' list.
			const std::int32_t direction = key == ui_key::page_up ? -1 : 1;
			const std::int32_t next      = settings->subsection( m_model ) + direction;
			if( next >= 0 && next < section_count )
				settings->set_subsection( m_model, next );
			else
				settings->turn_from( page_id, direction );
			return;
		}
		default:
			// a row's key with none focused yet takes the first row.
			if( !settings->page_row_key( key, shift ) &&
			    ( key == ui_key::left || key == ui_key::right || key == ui_key::enter || key == ui_key::numpad_enter ||
			      key == ui_key::space ) )
				settings->page_focus_edge( -1 );
			return;
		}
	}

	bool ViewsnapsPage::open( ) {
		return m_model != invalid_model && m_sources.m_ui->open( screen_id );
	}

	void ViewsnapsPage::close( ) {
		if( m_model != invalid_model )
			m_sources.m_ui->close( screen_id );
	}
}

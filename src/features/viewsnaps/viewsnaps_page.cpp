#include "viewsnaps_page.h"

#include "callback.h"
#include "screen_input.h"
#include "text.h"
#include "ui_bind.h"

#include <algorithm>
#include <cstdio>

namespace p2sr::viewsnaps {
	namespace {
		// the row fields RML binds: {{ route.title }}, route.yours and so on.
		const ui_field_t row_fields[]{
		    { "index", ui_value_t::integer, offsetof( page_row_t, m_index ), 0 },
		    { "yours", ui_value_t::toggle, offsetof( page_row_t, m_yours ), 0 },
		    { "can_use", ui_value_t::toggle, offsetof( page_row_t, m_can_use ), 0 },
		    { "current", ui_value_t::toggle, offsetof( page_row_t, m_current ), 0 },
		    { "map", ui_value_t::text, offsetof( page_row_t, m_map ), sizeof( page_row_t::m_map ) },
		    { "title", ui_value_t::text, offsetof( page_row_t, m_title ), sizeof( page_row_t::m_title ) },
		    { "name", ui_value_t::text, offsetof( page_row_t, m_name ), sizeof( page_row_t::m_name ) },
		    { "detail", ui_value_t::text, offsetof( page_row_t, m_detail ), sizeof( page_row_t::m_detail ) },
		    { "revert", ui_value_t::text, offsetof( page_row_t, m_revert ), sizeof( page_row_t::m_revert ) },
		    { "confirm", ui_value_t::text, offsetof( page_row_t, m_confirm ), sizeof( page_row_t::m_confirm ) },
		};

		// and those of a file that can't be read.
		const ui_field_t broken_fields[]{
		    { "map", ui_value_t::text, offsetof( broken_row_t, m_map ), sizeof( broken_row_t::m_map ) },
		    { "title", ui_value_t::text, offsetof( broken_row_t, m_title ), sizeof( broken_row_t::m_title ) },
		    { "text", ui_value_t::text, offsetof( broken_row_t, m_text ), sizeof( broken_row_t::m_text ) },
		};

		template < typename file_t >
		bool any_for_map( const std::vector< file_t >& files, const std::string& map ) {
			return std::any_of( files.begin( ), files.end( ),
			                    [ & ]( const file_t& file ) { return file.m_map == map; } );
		}

		// a route's own name beside its map's: nothing for one the community names after its map, or for the
		// player's copy of such a route.
		std::string own_name( const snap_route_t& route, const std::string& map,
		                      const std::vector< route_file_t >& community ) {
			if( !route.m_variant.empty( ) )
				return route_label( route );

			if( route.m_builtin )
				return { };

			for( const route_file_t& file : community ) {
				if( file.m_map != map )
					continue;

				for( const snap_route_t& theirs : file.m_routes ) {
					if( theirs.m_name == route.m_name )
						return { };
				}
			}

			return route_label( route );
		}

		// what the page lists: every map's routes, the picks and the map loaded now.
		struct page_routes_t {
			const std::vector< route_file_t >& m_yours;
			const std::vector< route_file_t >& m_community;
			const std::string&                 m_picks;
			const char*                        m_current_map;

			bool loaded_now( const route_file_t& file ) const {
				return m_current_map && m_current_map[ 0 ] && file.m_map == m_current_map;
			}
		};

		// "Orange. 3 snaps. Replaces the community routes.": the place tells routes of one name apart.
		void write_detail( const snap_route_t& route, bool replaces, page_row_t& row ) {
			std::string detail;

			settings::place_t place = route.m_places;
			place.m_maps.clear( );
			if( !place.empty( ) )
				detail = settings::place_label( place ) + ". ";

			const std::size_t snaps = route.m_steps.size( );
			detail += std::to_string( snaps ) + ( snaps == 1 ? " snap." : " snaps." );

			if( replaces )
				detail += " Replaces the community routes.";

			copy_text( row.m_detail, detail );
		}

		// a row for each route of one map's file, the player's or the community's.
		void add_rows( const route_file_t& file, bool yours, const page_routes_t& all,
		               std::vector< page_row_t >& rows ) {
			// what holds for the whole map.
			const std::string used      = used_pick( file.m_routes, picks_get( all.m_picks, file.m_map ) );
			const bool        community = any_for_map( all.m_community, file.m_map );
			const bool        current   = all.loaded_now( file );
			const std::string title     = settings::map_label( file.m_map );

			for( std::size_t at = 0; at < file.m_routes.size( ) && rows.size( ) < ViewsnapsPage::max_rows; ++at ) {
				const snap_route_t& route = file.m_routes[ at ];
				page_row_t          row{ };
				row.m_index   = static_cast< std::int32_t >( rows.size( ) );
				row.m_route   = static_cast< std::int32_t >( at );
				row.m_yours   = yours;
				row.m_current = current;
				row.m_can_use = !pick_matches( route, used );

				// its texts.
				copy_text( row.m_map, file.m_map );
				copy_text( row.m_title, title );
				copy_text( row.m_name, own_name( route, file.m_map, all.m_community ) );
				copy_text( row.m_revert, community ? "Revert" : "Delete" );
				copy_text( row.m_confirm, community ? "Go back to the community routes? Yours are deleted."
				                                    : "Delete your routes? This map has no community routes." );
				write_detail( route, yours && community, row );
				rows.push_back( row );
			}
		}

		// the rows of the player's files or the community's, the map loaded now first.
		void add_list( const std::vector< route_file_t >& files, bool yours, const page_routes_t& all,
		               std::vector< page_row_t >& rows ) {
			for( const bool current : { true, false } ) {
				for( const route_file_t& file : files ) {
					// the player's file replaces the community's for its map.
					const bool replaced = !yours && any_for_map( all.m_yours, file.m_map );

					if( !replaced && all.loaded_now( file ) == current )
						add_rows( file, yours, all, rows );
				}
			}
		}
	}

	std::int32_t question_row( const std::vector< page_row_t >& rows, const page_row_t& asked ) noexcept {
		for( const page_row_t& row : rows ) {
			const bool same_map = std::strcmp( row.m_map, asked.m_map ) == 0;
			if( row.m_yours && same_map && row.m_route == asked.m_route )
				return row.m_index;
		}

		return -1;
	}

	std::vector< page_row_t > list_rows( const std::vector< route_file_t >& yours,
	                                     const std::vector< route_file_t >& community, const std::string& picks,
	                                     const char* current_map ) {
		const page_routes_t       all{ yours, community, picks, current_map };
		std::vector< page_row_t > rows;

		add_list( yours, true, all, rows );
		add_list( community, false, all, rows );

		return rows;
	}

	std::int32_t yours_count( const std::vector< page_row_t >& rows ) noexcept {
		std::int32_t yours{ };
		for( const page_row_t& row : rows )
			yours += row.m_yours ? 1 : 0;

		return yours;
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

		m_sources = sources;
		m_rows.assign( max_rows, page_row_t{ } );
		m_broken.assign( max_broken, broken_row_t{ } );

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
		bind.list( "broken", broken_fields, m_broken.data( ), m_broken_count );
		bind.value( "confirm", m_confirm );
		bind.value( "can_make", m_can_make );
		bind.value( "loaded", m_loaded );
		bind.value( "loaded_map", m_loaded_map );
		bind.value( "yours", m_yours );

		bind.event< &ViewsnapsPage::use >( "use" );
		bind.event< &ViewsnapsPage::revert_pressed >( "revert" );
		bind.event< &ViewsnapsPage::cancel_revert >( "cancel" );
		bind.event< &ViewsnapsPage::make_yours >( "make_yours" );
		bind.event< &ViewsnapsPage::edit >( "edit" );
		bind.event< &ViewsnapsPage::edit_loaded >( "make" );
		bind.event< &ViewsnapsPage::opened >( "opened" );
		bind.event< &ViewsnapsPage::key >( "key" );
		bind.event< &ViewsnapsPage::close >( "close" );

		if( m_sources.m_settings )
			bind.also( add_to_settings( *m_sources.m_settings ) );

		return bind.m_bound;
	}

	// the page sits in Settings' navigation and search, which its document shows too.
	bool ViewsnapsPage::add_to_settings( settings::SettingsScreen& settings ) {
		if( !settings.bind_navigation( m_model ) || !settings.bind_search( m_model ) )
			return false;
		if( !settings.add_page( page_id, "Viewsnaps", screen_id ) ||
		    !settings.set_page_sections( page_id, section_count ) )
			return false;

		settings::search_source_t search{ };
		search.m_entries = member_callback< &ViewsnapsPage::search_entries >;
		search.m_show    = member_callback< &ViewsnapsPage::show_search_entry >;
		search.m_context = this;

		return settings.add_search_source( page_id, search );
	}

	// its settings, then each map with routes.
	void ViewsnapsPage::search_entries( settings::search_add_fn_t add, void* sink ) const {
		m_sources.m_settings->page_entries( page_id, 0, add, sink );

		for( std::size_t index = 0; index < m_count; ++index ) {
			const bool               yours = m_rows[ index ].m_yours;
			settings::search_entry_t route{ };
			route.m_label         = m_rows[ index ].m_title;
			route.m_description   = m_rows[ index ].m_detail;
			route.m_section       = yours ? "Your routes" : "Community routes";
			route.m_keywords      = m_rows[ index ].m_name;
			route.m_section_index = yours ? yours_section : community_section;
			route.m_item          = m_rows[ index ].m_index;
			add( sink, route );
		}
	}

	bool ViewsnapsPage::show_search_entry( std::int32_t subsection, std::int32_t item ) {
		settings::SettingsScreen& settings = *m_sources.m_settings;
		if( settings::SettingsScreen::page_row( item ) )
			return settings.show_page_row( m_model, page_id, subsection, item );

		if( !settings.show_page( page_id ) )
			return false;

		settings.set_subsection( m_model, subsection, item, true );
		return true;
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

		m_listening    = false;
		m_model        = invalid_model;
		m_count        = 0;
		m_broken_count = 0;
	}

	// -- the list --

	void ViewsnapsPage::opened( ) {
		refresh( );

		if( m_sources.m_settings )
			m_sources.m_settings->show_page_rows( page_id );
	}

	void ViewsnapsPage::map_loaded( const map_loaded_event_t& ) {
		if( m_model != invalid_model && m_sources.m_ui->showing( screen_id ) )
			refresh( );
	}

	void ViewsnapsPage::refresh( ) {
		if( m_model == invalid_model )
			return;

		// read the files, and what each map arms.
		std::vector< broken_file_t >      broken;
		const std::vector< route_file_t > yours     = read_route_files( m_sources.m_user_folder, false, &broken );
		const std::vector< route_file_t > community = read_route_files( m_sources.m_base_folder, true );
		const setting_id_t                picks_id  = m_sources.m_viewsnaps->picks_id( );
		const std::string                 picks     = picks_id != invalid_setting ? m_sources.m_config->text( picks_id ) : "";
		const char*                       map       = m_sources.m_state ? m_sources.m_state->m_map : "";

		// which route is a question open on?
		page_row_t asked{ };
		if( m_confirm >= 0 )
			asked = m_rows[ static_cast< std::size_t >( m_confirm ) ];

		// put them in the table the page shows.
		const std::vector< page_row_t > rows = list_rows( yours, community, picks, map );
		m_count                              = std::min( rows.size( ), m_rows.size( ) );
		std::copy( rows.begin( ), rows.begin( ) + static_cast< std::ptrdiff_t >( m_count ), m_rows.begin( ) );
		m_yours = yours_count( rows );

		// the question stays with its route (the page's own show reads again).
		m_confirm = question_row( rows, asked );

		// the player's files that can't be read, each with the reason.
		m_broken_count = std::min( broken.size( ), m_broken.size( ) );
		for( std::size_t index = 0; index < m_broken_count; ++index ) {
			const broken_file_t& file = broken[ index ];
			copy_text( m_broken[ index ].m_map, file.m_map );
			copy_text( m_broken[ index ].m_title, settings::map_label( file.m_map ) );
			copy_text( m_broken[ index ].m_text, broken_text( file ) );
		}

		// a loaded map without routes offers to make one, but not over a file that can't be read.
		const bool has_routes = any_for_map( yours, map ) || any_for_map( community, map );
		m_can_make            = map[ 0 ] && !has_routes && !any_for_map( broken, map );
		copy_text( m_loaded, settings::map_label( map ) );
		copy_text( m_loaded_map, map );

		m_sources.m_ui->dirty_all( m_model );
	}

	// -- Use --

	bool ViewsnapsPage::use( std::size_t index ) {
		if( index >= m_count || !m_rows[ index ].m_can_use )
			return false;

		// read the row's file again.
		const page_row_t& row    = m_rows[ index ];
		const std::string map    = row.m_map;
		const char*       folder = row.m_yours ? m_sources.m_user_folder : m_sources.m_base_folder;
		const auto        files  = read_route_files( folder, !row.m_yours );

		const auto file = std::find_if( files.begin( ), files.end( ),
		                                [ & ]( const route_file_t& each ) { return each.m_map == map; } );
		if( file == files.end( ) )
			return false;

		// the route is found by its place, since routes of one map often share a name.
		const auto place = static_cast< std::size_t >( row.m_route );
		if( place >= file->m_routes.size( ) || !m_sources.m_viewsnaps->pick_map( map, file->m_routes[ place ] ) )
			return false;

		refresh( );
		return true;
	}

	// -- Revert, or Delete without community routes --

	void ViewsnapsPage::revert_pressed( std::size_t index ) {
		if( m_confirm == static_cast< std::int32_t >( index ) )
			revert( index );
		else
			ask_revert( index );
	}

	bool ViewsnapsPage::revertible( std::size_t index ) const noexcept {
		return index < m_count && m_rows[ index ].m_yours;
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

		m_confirm           = -1;
		const bool reverted = m_sources.m_viewsnaps->reset_to_base( m_rows[ index ].m_map );
		refresh( );

		return reverted;
	}

	// -- Make it yours, and Edit --

	bool ViewsnapsPage::make_yours( std::size_t index ) {
		if( index >= m_count || m_rows[ index ].m_yours )
			return false;

		std::string error;
		const bool  made = m_sources.m_viewsnaps->make_yours( m_rows[ index ].m_map, error );
		if( !made )
			m_sources.m_ui->toast( error.c_str( ), toast_t::error );

		refresh( );
		return made;
	}

	bool ViewsnapsPage::edit( std::size_t index ) {
		if( index >= m_count )
			return false;

		if( !m_rows[ index ].m_current ) {
			char text[ 160 ];
			std::snprintf( text, sizeof( text ), "The route editor works in the map you are in: load %s first.",
			               m_rows[ index ].m_title );
			m_sources.m_ui->toast( text );

			return false;
		}

		return edit_loaded( );
	}

	bool ViewsnapsPage::edit_loaded( ) {
		return m_sources.m_edit && m_sources.m_edit( m_sources.m_context );
	}

	// -- the keys, opening and closing --

	void ViewsnapsPage::key( std::int32_t key, bool shift, bool control ) {
		if( key == ui_key::escape && m_confirm >= 0 ) {
			cancel_revert( );
			return;
		}

		settings::SettingsScreen* settings = m_sources.m_settings;
		if( !settings || !settings->own_page_key( m_model, page_id, key, shift, control ) )
			close( );
	}

	bool ViewsnapsPage::open( ) {
		return m_model != invalid_model && m_sources.m_ui->open( screen_id );
	}

	void ViewsnapsPage::close( ) {
		if( m_model != invalid_model )
			m_sources.m_ui->close( screen_id );
	}
}

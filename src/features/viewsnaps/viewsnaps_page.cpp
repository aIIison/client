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
		    { "in_use", ui_value_t::toggle, offsetof( page_row_t, m_in_use ), 0 },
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

		// a route's own name beside its map's: nothing for one the community names after its map, or for the
		// player's copy of such a route.
		std::string own_name( const snap_route_t& route, const route_file_t* community ) {
			if( !route.m_variant.empty( ) )
				return route_label( route );

			if( route.m_builtin )
				return { };

			// is it named as one of theirs?
			const bool copied = community && std::any_of( community->m_routes.begin( ), community->m_routes.end( ),
			                                              [ & ]( const snap_route_t& theirs ) {
				                                              return theirs.m_name == route.m_name;
			                                              } );

			return copied ? std::string{ } : route_label( route );
		}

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

		// one map's routes, and what they have in common.
		struct map_routes_t {
			std::string                        m_map;
			bool                               m_loaded;     // the map loaded now
			std::string                        m_pick;       // the key of the route picked for it
			const route_file_t*                m_community;  // the community's for it; null for none
			std::vector< const snap_route_t* > m_used;       // those that arm in one way or another it is played
			std::int32_t                       m_count;      // rows so far
		};

		map_routes_t routes_of( const page_routes_t& page, const std::string& map ) {
			map_routes_t routes{ };
			routes.m_map       = map;
			routes.m_loaded    = map == page.m_here.m_map;
			routes.m_pick      = picks_get( page.m_picks, map );
			routes.m_community = find_file( page.m_community, map );
			routes.m_used      = routes_in_use( page.m_routes, map, routes.m_pick );

			return routes;
		}

		// whether a route is the one in use, and whether Use makes it that. a map's pick is one name, so a route that has
		// it already gets nothing from another press.
		void mark_use( const page_routes_t& page, const map_routes_t& map, const snap_route_t& route, page_row_t& row ) {
			const bool arms  = &route == page.m_arms;
			const bool later = std::find( map.m_used.begin( ), map.m_used.end( ), &route ) != map.m_used.end( );
			const bool here  = map.m_loaded && route_holds( route, page.m_here, page.m_category );

			row.m_in_use  = map.m_loaded ? arms : later;
			row.m_can_use = !( here ? arms : later ) && !pick_matches( route, map.m_pick );
		}

		page_row_t make_row( const page_routes_t& page, const map_routes_t& map, const snap_route_t& route ) {
			page_row_t row{ };
			row.m_route   = map.m_count;
			row.m_yours   = !route.m_builtin;
			row.m_current = map.m_loaded;
			mark_use( page, map, route, row );

			// its texts.
			copy_text( row.m_map, map.m_map );
			copy_text( row.m_title, settings::map_label( map.m_map ) );
			copy_text( row.m_name, own_name( route, map.m_community ) );
			copy_text( row.m_revert, map.m_community ? "Revert" : "Delete" );
			copy_text( row.m_confirm, map.m_community ? revert_question : delete_question );
			write_detail( route, row.m_yours && map.m_community, row );

			return row;
		}

		// the rows of the player's routes or the community's, for the map loaded now or for the others.
		void add_rows( const page_routes_t& page, bool yours, bool loaded, std::vector< page_row_t >& rows ) {
			map_routes_t map{ };

			for( const snap_route_t& route : page.m_routes ) {
				const bool listed = route.m_builtin != yours && ( file_map( route ) == page.m_here.m_map ) == loaded;
				if( !listed || rows.size( ) >= ViewsnapsPage::max_rows )
					continue;

				// a map's routes stand together.
				if( map.m_map != file_map( route ) )
					map = routes_of( page, file_map( route ) );

				rows.push_back( make_row( page, map, route ) );
				rows.back( ).m_index = static_cast< std::int32_t >( rows.size( ) - 1 );
				++map.m_count;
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

	std::vector< page_row_t > list_rows( const page_routes_t& page ) {
		std::vector< page_row_t > rows;

		for( const bool yours : { true, false } ) {
			for( const bool loaded : { true, false } )
				add_rows( page, yours, loaded, rows );
		}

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

		// another map or mode moves the marks.
		if( sources.m_events ) {
			Events& events = *sources.m_events;
			events.add_listener< map_loaded_event_t >( member_callback< &ViewsnapsPage::moved< map_loaded_event_t > >, this );
			events.add_listener< mode_changed_event_t >( member_callback< &ViewsnapsPage::moved< mode_changed_event_t > >, this );
		}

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
		if( m_sources.m_events )
			m_sources.m_events->remove_listeners( this );

		if( m_model != invalid_model ) {
			if( m_sources.m_settings )
				m_sources.m_settings->unbind_navigation( m_model );

			m_sources.m_ui->close( screen_id );
			m_sources.m_ui->destroy_model( m_model );
		}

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

	template < typename event_t >
	void ViewsnapsPage::moved( const event_t& ) {
		if( m_model != invalid_model && m_sources.m_ui->showing( screen_id ) )
			refresh( );
	}

	void ViewsnapsPage::refresh( ) {
		if( m_model == invalid_model )
			return;

		// the routes as the player's files have them now, and what each map arms.
		Viewsnaps& snaps = *m_sources.m_viewsnaps;
		snaps.read_again( );

		const setting_id_t picks_id = snaps.picks_id( );
		const std::string  picks    = picks_id != invalid_setting ? m_sources.m_config->text( picks_id ) : "";

		page_routes_t page{ snaps.routes( ), snaps.base_files( ), picks };
		page.m_here = snaps.here( &page.m_category );
		page.m_arms = snaps.route( );

		// which route is a question open on?
		page_row_t asked{ };
		if( m_confirm >= 0 )
			asked = m_rows[ static_cast< std::size_t >( m_confirm ) ];

		// put them in the table the page shows.
		const std::vector< page_row_t > rows = list_rows( page );
		m_count                              = std::min( rows.size( ), m_rows.size( ) );
		std::copy( rows.begin( ), rows.begin( ) + static_cast< std::ptrdiff_t >( m_count ), m_rows.begin( ) );
		m_yours = yours_count( rows );

		// the question stays with its route (the page's own show reads again).
		m_confirm = question_row( rows, asked );

		// the player's files that can't be read, each with the reason.
		const std::vector< broken_file_t >& broken = snaps.broken_files( );
		m_broken_count                             = std::min( broken.size( ), m_broken.size( ) );

		for( std::size_t index = 0; index < m_broken_count; ++index ) {
			const broken_file_t& file = broken[ index ];
			copy_text( m_broken[ index ].m_map, file.m_map );
			copy_text( m_broken[ index ].m_title, settings::map_label( file.m_map ) );
			copy_text( m_broken[ index ].m_text, broken_text( file ) );
		}

		// a loaded map without routes offers to make one.
		const std::string& map = page.m_here.m_map;
		m_can_make             = !map.empty( ) && snaps.origin( ) == Viewsnaps::set_origin_t::none;
		copy_text( m_loaded, settings::map_label( map ) );
		copy_text( m_loaded_map, map );

		m_sources.m_ui->dirty_all( m_model );
	}

	// -- Use --

	bool ViewsnapsPage::use( std::size_t index ) {
		if( index >= m_count || !m_rows[ index ].m_can_use )
			return false;

		// the route is found by its place, since routes of one map often share a name.
		Viewsnaps&                        snaps = *m_sources.m_viewsnaps;
		const std::string                 map   = m_rows[ index ].m_map;
		const std::vector< snap_route_t > set   = snaps.set_of( map );
		const auto                        place = static_cast< std::size_t >( m_rows[ index ].m_route );

		if( place >= set.size( ) || !snaps.pick_map( map, set[ place ] ) )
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
